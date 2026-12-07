// SPDX-License-Identifier: GPL-3.0-or-later
// Pier: a macOS-style dock for KDE Plasma 6 on Wayland.
#include "dockbackend.h"
#include "docklayout.h"
#include "pierconfig.h"
#include "plasmaversion.h"
#include "settingsmodel.h"

#include <KConfigGroup>
#include <KConfigWatcher>
#include <KSharedConfig>
#include <LayerShellQt/Window>

#include <QApplication>
#include <QCommandLineParser>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QScreen>
#include <QSet>
#include <QStandardPaths>
#include <QTimer>

#include <cmath>

#include <dlfcn.h>
#include <link.h>

using namespace pier;

namespace {

// the version of the task library this process has loaded, from its file name (libtaskmanager.so.6.8.4)
QString taskLibraryVersion()
{
    QString version;
    if (void *lib = dlopen("libtaskmanager.so.6", RTLD_LAZY | RTLD_NOLOAD)) {
        link_map *map = nullptr;
        if (dlinfo(lib, RTLD_DI_LINKMAP, &map) == 0 && map) {
            version = QFileInfo(QFile::decodeName(map->l_name)).canonicalFilePath().section(QStringLiteral(".so."), 1);
        }
        dlclose(lib);
    }
    return version;
}

// False (and a notification) when this build is for another Plasma series: it would crash.
bool fitsThisPlasma()
{
    const QVersionNumber built = plasmaSeries(QStringLiteral(PIER_PLASMA_VERSION));
    const QVersionNumber running = plasmaSeries(taskLibraryVersion());
    if (built.isNull() || running.isNull() || built == running) {
        return true;
    }
    const QString text = QStringLiteral("This version of Pier is for Plasma %1, and this is Plasma %2. Update Pier to get the dock back.")
                             .arg(built.toString(), running.toString());
    qCritical("pier: %s", qPrintable(text));
    auto call = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.Notifications"), QStringLiteral("/org/freedesktop/Notifications"),
                                               QStringLiteral("org.freedesktop.Notifications"), QStringLiteral("Notify"));
    call << QStringLiteral("Pier") << 0u << QStringLiteral("preferences-desktop") << QStringLiteral("The dock needs an update") << text
         << QStringList() << QVariantMap() << 0;
    QDBusConnection::sessionBus().call(call, QDBus::Block, 10000);
    return false;
}

QScreen *pickScreen(const QString &name)
{
    const auto screens = QGuiApplication::screens();
    for (QScreen *s : screens) {
        if (s->name() == name) {
            return s;
        }
    }
    return QGuiApplication::primaryScreen();
}

// --demo: a scripted pointer instead of a real one, frames and per-frame geometry saved to DIR.
// Lets the zoom be checked (and measured) without touching anyone's mouse.
class DemoDriver : public QObject
{
public:
    DemoDriver(QQuickWindow *window, DockLayout *layout, const QString &dir)
        : m_window(window)
        , m_layout(layout)
        , m_dir(dir)
    {
        QDir().mkpath(dir);
        connect(window, &QQuickWindow::frameSwapped, this, &DemoDriver::onFrame, Qt::QueuedConnection);
        // keep frames coming even when the dock itself is idle
        auto *kick = new QTimer(this);
        connect(kick, &QTimer::timeout, window, &QQuickWindow::update);
        kick->start(8);
    }

private:
    void grab(const QString &name)
    {
        m_window->grabWindow().save(m_dir + QLatin1Char('/') + name + QStringLiteral(".png"));
    }

    void onFrame()
    {
        const double t = m_clock.isValid() ? m_clock.elapsed() / 1000.0 : 0.0;
        if (!m_clock.isValid()) {
            m_clock.start();
        }
        const double left = m_layout->contentLeft();
        const double right = m_layout->contentRight();
        const double p = m_layout->pitch();

        // timeline (seconds): rest, enter over the 3rd icon, sweep right to left and back, leave
        if (t < 0.4) {
            if (!m_restLeft) {
                m_restLeft = left;
                m_restRight = right;
            }
        } else if (t < 1.0) {
            m_layout->pointerMoved(m_restLeft + 2.5 * p);
        } else if (t < 3.0) {
            const double f = (t - 1.0) / 2.0; // 0..1
            m_layout->pointerMoved(m_restLeft + 2.5 * p + f * (m_restRight - m_restLeft - 5.0 * p));
        } else if (t < 3.3) {
            // hold at the right end
        } else if (t < 4.0) {
            m_layout->pointerLeft();
        } else {
            saveLog();
            QCoreApplication::quit();
            return;
        }

        if (t >= 0.35 && !m_done.contains(QStringLiteral("rest"))) {
            grab(QStringLiteral("1-rest"));
            m_done.insert(QStringLiteral("rest"));
        }
        if (t >= 0.95 && !m_done.contains(QStringLiteral("enter"))) {
            grab(QStringLiteral("2-hover"));
            m_done.insert(QStringLiteral("enter"));
        }
        if (t >= 2.0 && !m_done.contains(QStringLiteral("mid"))) {
            grab(QStringLiteral("3-sweep"));
            m_done.insert(QStringLiteral("mid"));
        }
        if (t >= 3.9 && !m_done.contains(QStringLiteral("leave"))) {
            grab(QStringLiteral("4-left"));
            m_done.insert(QStringLiteral("leave"));
        }

        QJsonObject frame;
        frame.insert(QStringLiteral("t"), t);
        frame.insert(QStringLiteral("h"), m_layout->hoverAmount());
        QJsonObject slotGeo;
        for (auto it = m_layout->geometry().cbegin(); it != m_layout->geometry().cend(); ++it) {
            slotGeo.insert(it.key(), QJsonArray{it->left, it->size});
        }
        frame.insert(QStringLiteral("slots"), slotGeo);
        m_log.append(frame);
    }

    void saveLog()
    {
        QFile f(m_dir + QStringLiteral("/frames.json"));
        if (f.open(QIODevice::WriteOnly)) {
            f.write(QJsonDocument(m_log).toJson(QJsonDocument::Compact));
        }
    }

    QQuickWindow *m_window;
    DockLayout *m_layout;
    QString m_dir;
    QElapsedTimer m_clock;
    double m_restLeft = 0;
    double m_restRight = 0;
    QSet<QString> m_done;
    QJsonArray m_log;
};

// Keeps the dock on its output. When monitors drop off (DisplayPort power saving, a replug) Qt
// briefly has no outputs at all and KWin closes the layer surface; nothing brings it back by
// itself (seen 2026-12-04 20:03: the dock stayed gone). Re-place it once the outputs settle.
class ScreenKeeper : public QObject
{
public:
    ScreenKeeper(QQuickWindow *window, DockBackend *backend, QString screenName, int height)
        : m_window(window)
        , m_backend(backend)
        , m_screenName(std::move(screenName))
        , m_height(height)
    {
        m_timer.setSingleShot(true);
        m_timer.setInterval(400); // outputs come back one by one; act once they have settled
        connect(&m_timer, &QTimer::timeout, this, &ScreenKeeper::place);
        const auto schedule = [this] {
            m_timer.start();
        };
        connect(qApp, &QGuiApplication::screenAdded, this, schedule);
        connect(qApp, &QGuiApplication::screenRemoved, this, schedule);
        connect(qApp, &QGuiApplication::primaryScreenChanged, this, schedule);
        connect(window, &QWindow::visibleChanged, this, [schedule](bool visible) {
            if (!visible) {
                schedule(); // closed by the compositor (its output went away)
            }
        });
    }

    void setScreenName(const QString &name)
    {
        m_screenName = name;
    }

    void setHeight(int height)
    {
        if (height != m_height) {
            m_height = height;
            if (m_window->isVisible()) {
                m_window->resize(m_window->width(), m_height); // the layer surface follows
            }
        }
    }

    void place()
    {
        QScreen *screen = pickScreen(m_screenName);
        if (!screen || screen->name().isEmpty()) {
            qInfo("pier: no outputs right now, waiting for one");
            return; // Qt's placeholder screen: wait for a real one (screenAdded fires)
        }
        if (m_window->isVisible() && m_window->screen() == screen && m_window->width() == screen->geometry().width()) {
            return;
        }
        qInfo("pier: placing the dock on %s", qPrintable(screen->name()));
        disconnect(m_geometryConn);
        m_geometryConn = connect(screen, &QScreen::geometryChanged, this, [this] {
            m_timer.start();
        });
        m_window->hide();
        m_window->setScreen(screen);
        m_window->resize(screen->geometry().width(), m_height);
        if (QGuiApplication::platformName() == QLatin1String("wayland")) {
            LayerShellQt::Window::get(m_window)->setScreen(screen);
        }
        m_backend->setScreen(screen);
        m_window->show();
    }

private:
    QQuickWindow *m_window;
    DockBackend *m_backend;
    QString m_screenName;
    int m_height;
    QTimer m_timer;
    QMetaObject::Connection m_geometryConn;
};

// --demo-dodge: needs a window covering the dock's spot (the nested-KWin test moves one there).
// Expect: dodged by itself, back when the pointer pushes the edge, dodged again after it leaves.
class DodgeDemo : public QObject
{
public:
    DodgeDemo(QQuickWindow *window, DockLayout *layout, DockBackend *backend, const QString &dir)
        : m_window(window)
        , m_layout(layout)
        , m_backend(backend)
        , m_dir(dir)
    {
        QDir().mkpath(dir);
        connect(window, &QQuickWindow::frameSwapped, this, &DodgeDemo::onFrame, Qt::QueuedConnection);
        auto *kick = new QTimer(this);
        connect(kick, &QTimer::timeout, window, &QQuickWindow::update);
        kick->start(8);
        m_clock.start();
    }

private:
    void grab(const QString &name)
    {
        if (!m_done.contains(name)) {
            m_window->grabWindow().save(m_dir + QLatin1Char('/') + name + QStringLiteral(".png"));
            m_done.insert(name);
        }
    }

    void onFrame()
    {
        const double t = m_clock.elapsed() / 1000.0;
        const double centre = (m_layout->restLeft() + m_layout->restRight()) / 2.0;
        if (t >= 1.2 && t < 2.4) {
            m_layout->pointerMoved(centre); // the pointer pushing against the edge strip
        } else if (t >= 2.4 && !m_left) {
            m_layout->pointerLeft();
            m_left = true;
        }
        if (t >= 1.1) {
            grab(QStringLiteral("1-dodged"));
        }
        if (t >= 2.2) {
            grab(QStringLiteral("2-revealed"));
        }
        if (t >= 3.4) {
            grab(QStringLiteral("3-dodged-again"));
        }
        QJsonObject f;
        f.insert(QStringLiteral("t"), t);
        f.insert(QStringLiteral("hide"), m_layout->hideAmount());
        f.insert(QStringLiteral("overlapped"), m_backend->overlapped());
        f.insert(QStringLiteral("pointer"), m_layout->pointerInside());
        m_log.append(f);
        if (t >= 3.6) {
            QFile out(m_dir + QStringLiteral("/frames.json"));
            if (out.open(QIODevice::WriteOnly)) {
                out.write(QJsonDocument(m_log).toJson(QJsonDocument::Compact));
            }
            QCoreApplication::quit();
        }
    }

    QQuickWindow *m_window;
    DockLayout *m_layout;
    DockBackend *m_backend;
    QString m_dir;
    QElapsedTimer m_clock;
    QSet<QString> m_done;
    QJsonArray m_log;
    bool m_left = false;
};

} // namespace

int main(int argc, char **argv)
{
    QApplication app(argc, argv); // QWidgets for the native context menus
    app.setApplicationName(QStringLiteral("pier"));
    app.setDesktopFileName(QStringLiteral("pier"));
    app.setQuitOnLastWindowClosed(false);

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("A macOS-style dock for KDE Plasma 6"));
    parser.addHelpOption();
    QCommandLineOption demo(QStringLiteral("demo"), QStringLiteral("Scripted pointer; save frames and geometry to <dir>, then quit."), QStringLiteral("dir"));
    QCommandLineOption screenOpt(QStringLiteral("screen"), QStringLiteral("Output to show the dock on (default: config, else primary)."), QStringLiteral("name"));
    QCommandLineOption demoDodge(QStringLiteral("demo-dodge"), QStringLiteral("Dodge test: frames and log to <dir>, then quit."), QStringLiteral("dir"));
    QCommandLineOption settingsOpt(QStringLiteral("settings"), QStringLiteral("Open the settings window."));
    parser.addOptions({demo, demoDodge, screenOpt, settingsOpt});
    parser.process(app);

    // --settings: the settings window instead of the dock (one at a time)
    if (parser.isSet(settingsOpt)) {
        QLockFile lock(QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation) + QStringLiteral("/pier-settings.lock"));
        if (!lock.tryLock(100)) {
            return 0; // already open
        }
        app.setQuitOnLastWindowClosed(true);
        // its own identity (pier-settings.desktop): the dock shows it as "Dock Settings" with an icon
        app.setDesktopFileName(QStringLiteral("pier-settings"));
        app.setApplicationDisplayName(QStringLiteral("Dock Settings"));
        SettingsModel model;
        QQmlApplicationEngine engine;
        engine.setInitialProperties({{QStringLiteral("settings"), QVariant::fromValue(static_cast<QObject *>(&model))}});
        engine.loadFromModule("Pier", "SettingsWindow");
        return engine.rootObjects().isEmpty() ? 1 : app.exec();
    }

    if (!fitsThisPlasma()) {
        return 0; // not a failure: the service must not restart it
    }

    KSharedConfig::Ptr config = KSharedConfig::openConfig(QStringLiteral("pierrc"));
    const PierConfig conf = PierConfig::load(config->group(QStringLiteral("General")));
    const QString screenOverride = parser.isSet(screenOpt) ? parser.value(screenOpt) : QString();

    const auto toZoom = [](const PierConfig &c) {
        return ZoomParams{c.iconSize, c.spacing, c.maxScale, c.reach};
    };
    const auto toSettings = [&screenOverride](const PierConfig &c) {
        DockBackend::Settings s;
        s.launchers = c.launchers;
        s.noGrouping = c.noGrouping;
        s.capsulePadding = c.capsulePadding;
        s.bottomMargin = c.bottomMargin;
        s.shelfOpacity = c.shelfOpacity;
        s.trueGlass = c.trueGlass;
        s.screen = screenOverride.isEmpty() ? c.screen : screenOverride;
        // "dodge": hide while a window covers the dock (no reserved space); "always": reserves space
        s.dodge = c.dodge;
        return s;
    };

    DockLayout layout(toZoom(conf));
    DockBackend backend(&layout, toSettings(conf));

    QQmlApplicationEngine engine;
    engine.setInitialProperties({
        {QStringLiteral("backend"), QVariant::fromValue(static_cast<QObject *>(&backend))},
        {QStringLiteral("layout"), QVariant::fromValue(static_cast<QObject *>(&layout))},
    });
    engine.loadFromModule("Pier", "Dock");
    if (engine.rootObjects().isEmpty()) {
        return 1;
    }
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    if (!window) {
        return 1;
    }

    // surface: shelf + gap + room above for the zoom, the bounce and the name label
    const auto surfaceHeight = [&backend] {
        return int(std::ceil(backend.capsuleHeight() + backend.bottomMargin() + backend.headroom()));
    };
    // "always": maximised windows stop at the shelf (not at the taller, mostly clear surface).
    // "dodge": no reserved space; windows may cover the dock's spot and the dock steps aside.
    const auto exclusiveZone = [&backend] {
        return backend.dodge() ? 0 : int(std::ceil(backend.capsuleHeight() + backend.bottomMargin()));
    };
    const bool wayland = QGuiApplication::platformName() == QLatin1String("wayland");
    if (wayland) {
        auto *ls = LayerShellQt::Window::get(window);
        ls->setScope(QStringLiteral("pier"));
        ls->setLayer(LayerShellQt::Window::LayerTop);
        ls->setAnchors(LayerShellQt::Window::Anchors(LayerShellQt::Window::AnchorBottom) | LayerShellQt::Window::AnchorLeft
                       | LayerShellQt::Window::AnchorRight);
        ls->setExclusiveZone(exclusiveZone());
        ls->setKeyboardInteractivity(LayerShellQt::Window::KeyboardInteractivityNone);
        ls->setWantsToBeOnActiveScreen(false);
        ls->setCloseOnDismissed(true); // output gone -> window closed -> ScreenKeeper re-places it
    }

    backend.attachWindow(window);
    auto *keeper = new ScreenKeeper(window, &backend, toSettings(conf).screen, surfaceHeight());
    keeper->place(); // first placement: shows the window

    // The settings window writes pierrc with a change notification: apply it live.
    KConfigWatcher::Ptr watcher = KConfigWatcher::create(config);
    QObject::connect(watcher.data(), &KConfigWatcher::configChanged, &app, [&](const KConfigGroup &group, const QByteArrayList &) {
        if (group.name() != QLatin1String("General")) {
            return;
        }
        const PierConfig c = PierConfig::load(group);
        layout.setParams(toZoom(c));
        backend.setAppearance(toSettings(c));
        if (wayland) {
            LayerShellQt::Window::get(window)->setExclusiveZone(exclusiveZone());
        }
        keeper->setHeight(surfaceHeight());
        keeper->setScreenName(toSettings(c).screen);
        keeper->place();
        qInfo("pier: settings applied (icon %.0f px, zoom %.2fx, %s)", c.iconSize, c.maxScale, c.dodge ? "dodge" : "always");
    });

    if (parser.isSet(demo)) {
        new DemoDriver(window, &layout, parser.value(demo));
    } else if (parser.isSet(demoDodge)) {
        new DodgeDemo(window, &layout, &backend, parser.value(demoDodge));
    }
    return app.exec();
}
