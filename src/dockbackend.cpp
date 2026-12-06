// SPDX-License-Identifier: GPL-3.0-or-later
#include "dockbackend.h"
#include "dodge.h"

#include <KConfigGroup>
#include <KSharedConfig>
#include <KWindowEffects>

#include <taskmanager/abstracttasksmodel.h>
#include <taskmanager/activityinfo.h>
#include <taskmanager/tasksmodel.h>
#include <taskmanager/virtualdesktopinfo.h>

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>
#include <QGuiApplication>
#include <QPalette>
#include <KIO/CommandLauncherJob>

#include <QCoreApplication>
#include <QDesktopServices>
#include <QIcon>
#include <QDir>
#include <QMenu>
#include <QMessageBox>
#include <QPainterPath>
#include <QProcess>
#include <QQuickItem>
#include <QRegion>
#include <QScreen>
#include <QStandardPaths>
#include <QTimer>
#include <QUrl>

using TaskManager::AbstractTasksModel;
using TaskManager::TasksModel;

namespace pier {

namespace {
constexpr double kDividerWeight = 0.42; // a divider's rest width, in pitches
constexpr int kHideDelayMs = 350;      // dodge: wait this long before sliding away

QString trashFilesDir()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/Trash/files");
}
}

DockBackend::DockBackend(DockLayout *layout, const Settings &settings, QObject *parent)
    : QObject(parent)
    , m_layout(layout)
    , m_settings(settings)
    , m_tasks(new TasksModel(this))
{
    // Set up the way Plasma's own icons-only task manager does (QML would call these hooks).
    m_tasks->classBegin();
    m_tasks->setGroupMode(TasksModel::GroupApplications);
    m_tasks->setGroupInline(false);
    m_tasks->setSortMode(TasksModel::SortManual);
    m_tasks->setSeparateLaunchers(true);
    m_tasks->setLaunchInPlace(true);
    m_tasks->setHideActivatedLaunchers(true);
    // like the macOS dock: every running app, whatever desktop or activity it is on
    m_tasks->setFilterByVirtualDesktop(false);
    m_tasks->setFilterByActivity(false);
    m_tasks->setFilterByScreen(false);
    m_tasks->setGroupingAppIdBlacklist(m_settings.noGrouping);
    m_tasks->setLauncherList(m_settings.launchers);
    m_tasks->componentComplete();

    // Coalesce model churn (a launch emits several signals) into one rebuild per event loop pass.
    auto *rebuild = new QTimer(this);
    rebuild->setSingleShot(true);
    rebuild->setInterval(0);
    connect(rebuild, &QTimer::timeout, this, &DockBackend::rebuildSlots);
    const auto schedule = [rebuild] {
        rebuild->start();
    };
    connect(m_tasks, &QAbstractItemModel::rowsInserted, this, schedule);
    connect(m_tasks, &QAbstractItemModel::rowsRemoved, this, schedule);
    connect(m_tasks, &QAbstractItemModel::rowsMoved, this, schedule);
    connect(m_tasks, &QAbstractItemModel::modelReset, this, schedule);
    connect(m_tasks, &QAbstractItemModel::layoutChanged, this, schedule);
    connect(m_tasks, &QAbstractItemModel::dataChanged, this, schedule);
    connect(m_tasks, &TasksModel::launcherListChanged, this, [this] {
        if (m_dragRow < 0) {
            saveLaunchers();
        }
    });

    // trash full/empty icon
    QDir().mkpath(trashFilesDir());
    m_trashWatcher.addPath(trashFilesDir());
    connect(&m_trashWatcher, &QFileSystemWatcher::directoryChanged, this, &DockBackend::updateTrash);
    updateTrash();

    connect(m_layout, &DockLayout::frameChanged, this, &DockBackend::updateRegions);

    // Icon theme switched (System Settings, plasma-changeicons): KIconLoader announces it on the bus.
    QDBusConnection::sessionBus().connect(QString(), QStringLiteral("/KIconLoader"), QStringLiteral("org.kde.KIconLoader"),
                                          QStringLiteral("iconChanged"), this, SLOT(onIconThemeChanged()));

    // True Glass: find the effect now, and again whenever KWin (re)starts
    auto *kwinWatcher = new QDBusServiceWatcher(QStringLiteral("org.kde.KWin"), QDBusConnection::sessionBus(),
                                                QDBusServiceWatcher::WatchForRegistration, this);
    connect(kwinWatcher, &QDBusServiceWatcher::serviceRegistered, this, &DockBackend::checkGlass);
    // and when the effect is switched on or off in Desktop Effects
    const QString glassPath = QStringLiteral("/PierTrueGlass"), glassIface = QStringLiteral("io.github.trycoffee.Pier.TrueGlass");
    QDBusConnection::sessionBus().connect(QStringLiteral("org.kde.KWin"), glassPath, glassIface, QStringLiteral("started"), this,
                                          SLOT(checkGlass()));
    QDBusConnection::sessionBus().connect(QStringLiteral("org.kde.KWin"), glassPath, glassIface, QStringLiteral("stopped"), this,
                                          SLOT(onGlassStopped()));
    checkGlass();

    // Dodge: a second, windows-only model of what is on this desktop/activity/screen, not minimised.
    // Always there, so dodging can be switched on and off live from the settings window.
    {
        m_desktops = new TaskManager::VirtualDesktopInfo(this);
        m_activities = new TaskManager::ActivityInfo(this);
        m_windows = new TasksModel(this);
        m_windows->classBegin();
        m_windows->setGroupMode(TasksModel::GroupDisabled);
        m_windows->setFilterByVirtualDesktop(true);
        m_windows->setVirtualDesktop(m_desktops->currentDesktop());
        m_windows->setFilterByActivity(true);
        m_windows->setActivity(m_activities->currentActivity());
        m_windows->setFilterByScreen(true);
        m_windows->setFilterMinimized(true);
        m_windows->setFilterHidden(true);
        m_windows->componentComplete();
        connect(m_desktops, &TaskManager::VirtualDesktopInfo::currentDesktopChanged, this, [this] {
            m_windows->setVirtualDesktop(m_desktops->currentDesktop());
        });
        connect(m_activities, &TaskManager::ActivityInfo::currentActivityChanged, this, [this] {
            m_windows->setActivity(m_activities->currentActivity());
        });
        m_overlapTimer.setSingleShot(true);
        m_overlapTimer.setInterval(0);
        connect(&m_overlapTimer, &QTimer::timeout, this, &DockBackend::updateOverlap);
        const auto recheck = [this] {
            m_overlapTimer.start();
        };
        connect(m_windows, &QAbstractItemModel::rowsInserted, this, recheck);
        connect(m_windows, &QAbstractItemModel::rowsRemoved, this, recheck);
        connect(m_windows, &QAbstractItemModel::modelReset, this, recheck);
        connect(m_windows, &QAbstractItemModel::layoutChanged, this, recheck);
        connect(m_windows, &QAbstractItemModel::dataChanged, this, recheck);
        connect(this, &DockBackend::rowKeysChanged, this, recheck); // the dock's width changed

        m_hideTimer.setSingleShot(true);
        m_hideTimer.setInterval(kHideDelayMs);
        connect(&m_hideTimer, &QTimer::timeout, this, [this] {
            const DodgeInputs in{m_settings.dodge, m_overlapped, m_layout->pointerInside(), m_menusOpen > 0 || m_dragRow >= 0,
                                 m_tasks->anyTaskDemandsAttention()};
            if (!dodgeWantsShown(in)) {
                m_layout->setHidden(true);
            }
        });
        connect(m_layout, &DockLayout::pointerInsideChanged, this, &DockBackend::evaluateDodge);
        connect(m_tasks, &TasksModel::anyTaskDemandsAttentionChanged, this, &DockBackend::evaluateDodge);
        connect(this, &DockBackend::draggingRowChanged, this, &DockBackend::evaluateDodge);
    }
    rebuildSlots();
}

QRect DockBackend::dockRectGlobal() const
{
    if (!m_window || !m_window->screen()) {
        return {};
    }
    // the dock at REST (zooming never changes what counts as overlap), down to the screen edge
    const QRect screen = m_window->screen()->geometry();
    const double pad = m_settings.capsulePadding;
    const double top = screen.height() - m_settings.bottomMargin - capsuleHeight();
    return QRectF(screen.x() + m_layout->restLeft() - pad, screen.y() + top,
                  m_layout->restRight() - m_layout->restLeft() + 2 * pad, screen.height() - top)
        .toAlignedRect();
}

void DockBackend::updateOverlap()
{
    if (!m_windows) {
        return;
    }
    const QRect dock = dockRectGlobal();
    bool overlapped = false;
    for (int row = 0; row < m_windows->rowCount() && !overlapped; ++row) {
        const QModelIndex idx = m_windows->index(row, 0);
        if (!idx.data(AbstractTasksModel::IsWindow).toBool()) {
            continue;
        }
        overlapped = idx.data(AbstractTasksModel::Geometry).toRect().intersects(dock);
    }
    if (overlapped != m_overlapped) {
        m_overlapped = overlapped;
        Q_EMIT overlappedChanged();
    }
    evaluateDodge();
}

void DockBackend::evaluateDodge()
{
    if (!m_windows) {
        return;
    }
    const DodgeInputs in{m_settings.dodge, m_overlapped, m_layout->pointerInside(), m_menusOpen > 0 || m_dragRow >= 0,
                         m_tasks->anyTaskDemandsAttention()};
    if (dodgeWantsShown(in)) {
        m_hideTimer.stop();
        m_layout->setHidden(false);
    } else if (!m_layout->hiddenTarget() && !m_hideTimer.isActive()) {
        m_hideTimer.start();
    }
}

DockBackend::~DockBackend() = default;

QObject *DockBackend::tasksModelObject() const
{
    return m_tasks;
}

qreal DockBackend::capsuleHeight() const
{
    return m_layout->iconSize() + 2.0 * m_settings.capsulePadding;
}

qreal DockBackend::headroom() const
{
    // room above the capsule for the magnified icon, the launch bounce and the name label
    return m_layout->iconSize() * (m_layout->maxScale() - 1.0) + 46.0;
}

bool DockBackend::isPinned(int row) const
{
    const QModelIndex idx = m_tasks->index(row, 0);
    return idx.data(AbstractTasksModel::IsLauncher).toBool() || idx.data(AbstractTasksModel::HasLauncher).toBool();
}

void DockBackend::rebuildSlots()
{
    QStringList keys;
    QList<DockLayout::SlotSpec> specs;
    QHash<QString, int> seen;
    bool sawPinned = false;
    bool dividerPlaced = false;

    for (int row = 0; row < m_tasks->rowCount(); ++row) {
        const QModelIndex idx = m_tasks->index(row, 0);
        QString key = idx.data(AbstractTasksModel::AppId).toString();
        if (key.isEmpty()) {
            key = idx.data(AbstractTasksModel::LauncherUrlWithoutIcon).toUrl().toString();
        }
        if (key.isEmpty()) {
            key = QStringLiteral("row:") + idx.data(Qt::DisplayRole).toString();
        }
        const int n = seen.value(key, 0);
        seen.insert(key, n + 1);
        if (n > 0) {
            key += QStringLiteral("#%1").arg(n + 1); // e.g. a launch in progress next to its launcher
        }
        keys.append(key);

        const bool pinned = isPinned(row);
        if (!pinned && sawPinned && !dividerPlaced) {
            specs.append({QStringLiteral("::divider-apps"), kDividerWeight, false});
            dividerPlaced = true;
        }
        sawPinned = sawPinned || pinned;
        specs.append({key, 1.0, true});
    }
    QStringList dividers;
    if (dividerPlaced) {
        dividers.append(QStringLiteral("::divider-apps"));
    }
    specs.append({QStringLiteral("::divider-trash"), kDividerWeight, false});
    dividers.append(QStringLiteral("::divider-trash"));
    specs.append({trashKey(), 1.0, true});

    m_layout->setSlots(specs); // returns at once when the slots are unchanged
    // Row data changes all the time (window titles): only tell QML when the keys really changed,
    // or every delegate re-binds and the divider delegates get rebuilt for nothing.
    if (keys != m_rowKeys || dividers != m_dividerKeys) {
        m_rowKeys = keys;
        m_dividerKeys = dividers;
        Q_EMIT rowKeysChanged();
    }
}

void DockBackend::setAppearance(const Settings &settings)
{
    m_settings.capsulePadding = settings.capsulePadding;
    m_settings.bottomMargin = settings.bottomMargin;
    m_settings.shelfOpacity = settings.shelfOpacity;
    m_settings.dodge = settings.dodge;
    if (m_settings.trueGlass != settings.trueGlass) {
        m_settings.trueGlass = settings.trueGlass;
        Q_EMIT glassActiveChanged();
        if (m_settings.trueGlass) {
            checkGlass(); // installed or loaded since the last look?
        }
    }
    m_lastGlass = QRectF(); // the tint follows the opacity: send again
    if (m_settings.noGrouping != settings.noGrouping) {
        m_settings.noGrouping = settings.noGrouping;
        m_tasks->setGroupingAppIdBlacklist(m_settings.noGrouping);
    }
    m_layout->setSlideDistance(capsuleHeight() + m_settings.bottomMargin + 4.0);
    Q_EMIT metricsChanged();
    m_lastMask = QRect();
    m_overlapTimer.start(); // the dock's rest rectangle may have changed size
    evaluateDodge();
    updateRegions();
}

void DockBackend::addSettingsAction(QMenu *menu)
{
    menu->addSeparator();
    menu->addAction(QIcon::fromTheme(QStringLiteral("configure")), QStringLiteral("Dock Settings…"), this, &DockBackend::openSettings);
}

void DockBackend::openSettings()
{
    // through KIO like any app launch: its own systemd scope (a dock restart does not take it
    // down) and an XDG activation token from this click, so it opens focused in front
    auto *job = new KIO::CommandLauncherJob(QCoreApplication::applicationFilePath(), {QStringLiteral("--settings")});
    job->setDesktopName(QStringLiteral("pier-settings"));
    job->start();
}

void DockBackend::showShelfMenu(QQuickItem *delegate, qreal x, qreal y)
{
    auto *menu = new QMenu;
    menu->addSection(QStringLiteral("Pier"));
    menu->addAction(QIcon::fromTheme(QStringLiteral("configure")), QStringLiteral("Dock Settings…"), this, &DockBackend::openSettings);
    popupMenu(menu, delegate, x, y);
}

void DockBackend::attachWindow(QQuickWindow *window)
{
    m_window = window;
    // slide far enough that nothing of the shelf (or a running dot) stays visible
    m_layout->setSlideDistance(capsuleHeight() + m_settings.bottomMargin + 4.0);
    setScreen(window->screen());
}

void DockBackend::setScreen(QScreen *screen)
{
    disconnect(m_screenGeometryConn);
    if (m_windows && screen) {
        m_windows->setScreenGeometry(screen->geometry());
        m_screenGeometryConn = connect(screen, &QScreen::geometryChanged, this, [this](const QRect &geometry) {
            m_windows->setScreenGeometry(geometry);
            m_overlapTimer.start();
        });
        m_overlapTimer.start();
    }
    m_lastMask = QRect(); // a new surface needs its input region and blur set again
    updateRegions();
}

void DockBackend::updateRegions()
{
    if (!m_window) {
        return;
    }
    const double h = m_window->height();
    const double pad = m_settings.capsulePadding;
    const double slide = m_layout->hideOffset(); // dodge: everything moves down by this much

    if (m_layout->hideAmount() >= 0.999) {
        // Hidden: only a 1 px strip along the screen edge under the dock catches the pointer;
        // pushing against the edge there brings the dock back. No blur.
        const QRect strip = QRectF(m_layout->restLeft() - pad, h - 1, m_layout->restRight() - m_layout->restLeft() + 2 * pad, 1).toAlignedRect();
        if (strip != m_lastMask) {
            m_lastMask = strip;
            m_window->setMask(QRegion(strip));
            KWindowEffects::enableBlurBehind(m_window, false);
            clearGlass();
        }
        return;
    }

    const double capTop = h - m_settings.bottomMargin - capsuleHeight() + slide;
    const QRectF capsule(m_layout->contentLeft() - pad, capTop, m_layout->contentRight() - m_layout->contentLeft() + 2 * pad, capsuleHeight());
    const double baseline = h - m_settings.bottomMargin - pad + slide;

    // Input goes to the capsule (down to the screen edge, so the pointer that revealed the dock
    // from the edge strip is already inside it) and to the magnified icons; the rest falls through.
    QRegion input(QRectF(capsule.left(), capsule.top(), capsule.width(), h - capsule.top()).toAlignedRect());
    for (const auto &g : m_layout->geometry()) {
        if (g.isIcon && g.size > 0) {
            input += QRectF(g.left, baseline - g.size, g.size, g.size).toAlignedRect();
        }
    }
    if (input.boundingRect() == m_lastMask && !m_layout->animating()) {
        return;
    }
    m_lastMask = input.boundingRect();
    m_window->setMask(input);

    const double radius = std::min(capsuleHeight() * 0.32, 18.0);
    if (glassActive()) {
        // True Glass: the KWin effect draws the shelf (it blurs and bends the backdrop itself)
        if (!m_glassSent) {
            KWindowEffects::enableBlurBehind(m_window, false);
        }
        sendGlass(capsule, radius);
        return;
    }
    clearGlass();
    // Frosted: KWin blurs only behind the rounded capsule
    QPainterPath path;
    path.addRoundedRect(capsule, radius, radius);
    KWindowEffects::enableBlurBehind(m_window, true, QRegion(path.toFillPolygon().toPolygon()));
}

namespace
{
QDBusMessage glassCall(const QString &method)
{
    return QDBusMessage::createMethodCall(QStringLiteral("org.kde.KWin"), QStringLiteral("/PierTrueGlass"),
                                          QStringLiteral("io.github.trycoffee.Pier.TrueGlass"), method);
}
} // namespace

void DockBackend::checkGlass()
{
    auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(glassCall(QStringLiteral("version"))), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        const QDBusPendingReply<uint> reply = *w;
        setGlassAvailable(reply.isValid());
        w->deleteLater();
    });
}

void DockBackend::onGlassStopped()
{
    m_glassSent = false; // the effect forgot it with everything else
    setGlassAvailable(false);
}

void DockBackend::setGlassAvailable(bool available)
{
    if (available == m_glassAvailable) {
        return;
    }
    m_glassAvailable = available;
    m_glassSent = false;
    m_lastGlass = QRectF();
    qInfo("pier: True Glass effect %s", available ? "found" : "not loaded (shelf stays frosted)");
    Q_EMIT glassActiveChanged();
    m_lastMask = QRect();
    updateRegions();
}

void DockBackend::sendGlass(const QRectF &shelf, double radius)
{
    if (m_glassSent && shelf == m_lastGlass && radius == m_lastGlassRadius) {
        return;
    }
    m_lastGlass = shelf;
    m_lastGlassRadius = radius;
    m_glassSent = true;
    // a light tint of the colour scheme's window colour over the glass
    const QColor tint = QGuiApplication::palette().color(QPalette::Window);
    auto call = glassCall(QStringLiteral("setGlass"));
    // D-Bus has no float: QColor's components go as doubles
    call << shelf.x() << shelf.y() << shelf.width() << shelf.height() << radius << double(tint.redF()) << double(tint.greenF())
         << double(tint.blueF()) << m_settings.shelfOpacity * 0.35;
    auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(call), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        if (w->isError()) {
            setGlassAvailable(false); // effect unloaded: frosted again, look again when KWin restarts
        }
        w->deleteLater();
    });
}

void DockBackend::clearGlass()
{
    if (!m_glassSent) {
        return;
    }
    m_glassSent = false;
    m_lastGlass = QRectF();
    QDBusConnection::sessionBus().call(glassCall(QStringLiteral("clearGlass")), QDBus::NoBlock);
}

void DockBackend::activate(int row, QQuickItem *delegate)
{
    const QModelIndex idx = m_tasks->index(row, 0);
    if (!idx.isValid()) {
        return;
    }
    if (idx.data(AbstractTasksModel::IsLauncher).toBool() || idx.data(AbstractTasksModel::IsStartup).toBool()) {
        m_tasks->requestActivate(idx); // a launcher launches
        return;
    }
    publishGeometry(row, delegate);
    if (idx.data(AbstractTasksModel::IsGroupParent).toBool()) {
        // several windows: cycle if one of them is active, else raise the most recently used one
        const int n = m_tasks->rowCount(idx);
        int active = -1;
        for (int i = 0; i < n; ++i) {
            if (m_tasks->index(i, 0, idx).data(AbstractTasksModel::IsActive).toBool()) {
                active = i;
            }
        }
        if (active >= 0) {
            m_tasks->requestActivate(m_tasks->index((active + 1) % n, 0, idx));
            return;
        }
        int best = 0;
        QVariant bestTime;
        for (int i = 0; i < n; ++i) {
            const QVariant t = m_tasks->index(i, 0, idx).data(AbstractTasksModel::LastActivated);
            if (t.isValid() && (!bestTime.isValid() || t.toDateTime() > bestTime.toDateTime())) {
                bestTime = t;
                best = i;
            }
        }
        m_tasks->requestActivate(m_tasks->index(best, 0, idx));
        return;
    }
    if (idx.data(AbstractTasksModel::IsMinimized).toBool()) {
        m_tasks->requestToggleMinimized(idx);
        m_tasks->requestActivate(idx);
    } else if (idx.data(AbstractTasksModel::IsActive).toBool()) {
        m_tasks->requestToggleMinimized(idx);
    } else {
        m_tasks->requestActivate(idx);
    }
}

void DockBackend::newInstance(int row)
{
    const QModelIndex idx = m_tasks->index(row, 0);
    if (idx.isValid()) {
        m_tasks->requestNewInstance(idx);
    }
}

void DockBackend::publishGeometry(int row, QQuickItem *delegate)
{
    const QModelIndex idx = m_tasks->index(row, 0);
    if (!idx.isValid() || !delegate || idx.data(AbstractTasksModel::IsLauncher).toBool()) {
        return;
    }
    // window-relative on Wayland: KWin's minimise animations aim at this rectangle
    const QRect r = delegate->mapRectToScene(QRectF(0, 0, delegate->width(), delegate->height())).toAlignedRect();
    m_tasks->requestPublishDelegateGeometry(idx, r, delegate);
}

void DockBackend::popupMenu(QMenu *menu, QQuickItem *delegate, qreal x, qreal y)
{
    menu->setAttribute(Qt::WA_DeleteOnClose);
    // the dock stays up while its menu is open, even if a window covers its spot
    ++m_menusOpen;
    connect(menu, &QMenu::aboutToHide, this, [this] {
        m_menusOpen = std::max(0, m_menusOpen - 1);
        evaluateDodge();
    });
    menu->winId(); // creates the native window so it can get a transient parent
    if (m_window && menu->windowHandle()) {
        menu->windowHandle()->setTransientParent(m_window);
    }
    QPointF pos(x, y);
    if (delegate) {
        pos = delegate->mapToGlobal(pos);
    }
    menu->popup(pos.toPoint());
}

void DockBackend::showMenu(int row, QQuickItem *delegate, qreal x, qreal y)
{
    const QPersistentModelIndex idx(m_tasks->index(row, 0));
    if (!idx.isValid()) {
        return;
    }
    auto *menu = new QMenu;
    menu->addSection(idx.data(AbstractTasksModel::AppName).toString());

    const bool isWindow = idx.data(AbstractTasksModel::IsWindow).toBool() || idx.data(AbstractTasksModel::IsGroupParent).toBool();
    if (!isWindow) {
        menu->addAction(QIcon::fromTheme(QStringLiteral("system-run")), QStringLiteral("Open"), this, [this, idx] {
            m_tasks->requestActivate(idx);
        });
    } else if (idx.data(AbstractTasksModel::CanLaunchNewInstance).toBool()) {
        menu->addAction(QIcon::fromTheme(QStringLiteral("window-new")), QStringLiteral("New Window"), this, [this, idx] {
            m_tasks->requestNewInstance(idx);
        });
    }

    const QUrl launcher = idx.data(AbstractTasksModel::LauncherUrlWithoutIcon).toUrl();
    if (launcher.isValid() && !launcher.isEmpty()) {
        if (m_tasks->launcherPosition(launcher) >= 0) {
            menu->addAction(QIcon::fromTheme(QStringLiteral("window-unpin")), QStringLiteral("Remove from Dock"), this, [this, launcher] {
                m_tasks->requestRemoveLauncher(launcher);
            });
        } else {
            menu->addAction(QIcon::fromTheme(QStringLiteral("window-pin")), QStringLiteral("Keep in Dock"), this, [this, launcher] {
                m_tasks->requestAddLauncher(launcher);
            });
        }
    }

    if (isWindow) {
        menu->addSeparator();
        const bool group = idx.data(AbstractTasksModel::IsGroupParent).toBool();
        menu->addAction(QIcon::fromTheme(QStringLiteral("window-close")), group ? QStringLiteral("Close All Windows") : QStringLiteral("Close"), this, [this, idx] {
            m_tasks->requestClose(idx);
        });
    }
    addSettingsAction(menu);
    popupMenu(menu, delegate, x, y);
}

void DockBackend::openTrash()
{
    QDesktopServices::openUrl(QUrl(QStringLiteral("trash:/")));
}

void DockBackend::showTrashMenu(QQuickItem *delegate, qreal x, qreal y)
{
    auto *menu = new QMenu;
    menu->addSection(QStringLiteral("Trash"));
    menu->addAction(QIcon::fromTheme(QStringLiteral("document-open-folder")), QStringLiteral("Open"), this, &DockBackend::openTrash);
    QAction *empty = menu->addAction(QIcon::fromTheme(QStringLiteral("trash-empty")), QStringLiteral("Empty Trash…"), this, [] {
        const auto answer = QMessageBox::question(nullptr, QStringLiteral("Empty Trash"),
                                                  QStringLiteral("Permanently delete everything in the Trash?"),
                                                  QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel);
        if (answer == QMessageBox::Yes) {
            QProcess::startDetached(QStringLiteral("ktrash6"), {QStringLiteral("--empty")});
        }
    });
    empty->setEnabled(m_trashFull);
    addSettingsAction(menu);
    popupMenu(menu, delegate, x, y);
}

void DockBackend::updateTrash()
{
    const bool full = !QDir(trashFilesDir()).isEmpty(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System);
    if (full != m_trashFull) {
        m_trashFull = full;
        Q_EMIT trashFullChanged();
    }
}

void DockBackend::onIconThemeChanged()
{
    // One switch arrives as several signals (one per icon group), and the platform theme hears
    // them too and switches QIcon's theme: wait until they have settled, then refresh once.
    if (!m_iconTimer.isSingleShot()) {
        m_iconTimer.setSingleShot(true);
        m_iconTimer.setInterval(300);
        connect(&m_iconTimer, &QTimer::timeout, this, [this] {
            ++m_iconEpoch;
            qInfo("pier: icon theme is now %s", qPrintable(QIcon::themeName()));
            Q_EMIT iconEpochChanged();
        });
    }
    m_iconTimer.start();
}

QVariant DockBackend::themed(const QVariant &icon, int epoch) const
{
    Q_UNUSED(epoch) // only there to make the QML binding depend on it
    if (icon.typeId() == QMetaType::QString) {
        return QIcon::fromTheme(icon.toString());
    }
    const QIcon qicon = icon.value<QIcon>();
    if (!qicon.name().isEmpty()) {
        return QIcon::fromTheme(qicon.name(), qicon); // fresh lookup -> new cache key -> repainted
    }
    return icon; // a file icon (e.g. Resolve's PNG): not themed
}

void DockBackend::beginDrag(int row)
{
    if (row < 0 || row >= m_tasks->rowCount() || !isPinned(row)) {
        return;
    }
    m_dragRow = row;
    Q_EMIT draggingRowChanged();
}

void DockBackend::dragTo(qreal x)
{
    if (m_dragRow < 0) {
        return;
    }
    // the pinned row whose slot centre is nearest to the pointer
    int target = m_dragRow;
    double best = 1e9;
    for (int row = 0; row < m_rowKeys.size() && row < m_tasks->rowCount(); ++row) {
        if (!isPinned(row)) {
            continue;
        }
        const double d = std::abs(m_layout->slotCenter(m_rowKeys[row]) - x);
        if (d < best) {
            best = d;
            target = row;
        }
    }
    if (target != m_dragRow && m_tasks->move(m_dragRow, target)) {
        m_dragRow = target;
        Q_EMIT draggingRowChanged();
    }
}

void DockBackend::endDrag()
{
    if (m_dragRow < 0) {
        return;
    }
    m_dragRow = -1;
    m_tasks->syncLaunchers();
    saveLaunchers();
    Q_EMIT draggingRowChanged();
}

void DockBackend::saveLaunchers()
{
    KConfigGroup group(KSharedConfig::openConfig(QStringLiteral("pierrc")), QStringLiteral("General"));
    group.writeEntry("launchers", m_tasks->launcherList());
    group.sync();
}

} // namespace pier
