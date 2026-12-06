// SPDX-License-Identifier: GPL-3.0-or-later
#include "settingsmodel.h"

#include <KConfigGroup>

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>

#include <QGuiApplication>
#include <QScreen>

namespace pier {

SettingsModel::SettingsModel(QObject *parent)
    : QObject(parent)
    , m_config(KSharedConfig::openConfig(QStringLiteral("pierrc")))
    , m_c(PierConfig::load(m_config->group(QStringLiteral("General"))))
{
    // a slider sends many values per second: write at most every 120 ms, and once more at the end
    m_saveTimer.setSingleShot(true);
    m_saveTimer.setInterval(120);
    connect(&m_saveTimer, &QTimer::timeout, this, &SettingsModel::save);

    // is the True Glass effect loaded in KWin? (the window says so next to the style choice)
    checkGlass();
    const QString path = QStringLiteral("/PierTrueGlass"), iface = QStringLiteral("io.github.trycoffee.Pier.TrueGlass");
    QDBusConnection::sessionBus().connect(QStringLiteral("org.kde.KWin"), path, iface, QStringLiteral("started"), this, SLOT(checkGlass()));
    QDBusConnection::sessionBus().connect(QStringLiteral("org.kde.KWin"), path, iface, QStringLiteral("stopped"), this, SLOT(onGlassStopped()));
}

void SettingsModel::onGlassStopped()
{
    m_glassAvailable = false;
    Q_EMIT trueGlassAvailableChanged();
}

void SettingsModel::checkGlass()
{
    const auto call = QDBusMessage::createMethodCall(QStringLiteral("org.kde.KWin"), QStringLiteral("/PierTrueGlass"),
                                                     QStringLiteral("io.github.trycoffee.Pier.TrueGlass"), QStringLiteral("version"));
    auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(call), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        const QDBusPendingReply<uint> reply = *w;
        m_glassAvailable = reply.isValid();
        Q_EMIT trueGlassAvailableChanged();
        w->deleteLater();
    });
}

SettingsModel::~SettingsModel()
{
    if (m_saveTimer.isActive()) {
        save();
    }
}

QStringList SettingsModel::screens() const
{
    QStringList names{QString()};
    for (const QScreen *s : QGuiApplication::screens()) {
        if (!s->name().isEmpty()) {
            names.append(s->name());
        }
    }
    if (!m_c.screen.isEmpty() && !names.contains(m_c.screen)) {
        names.append(m_c.screen); // pinned to an output that is off right now: keep it selectable
    }
    return names;
}

void SettingsModel::set(double &field, double value)
{
    if (qFuzzyCompare(field, value)) {
        return;
    }
    field = value;
    Q_EMIT changed();
    if (!m_saveTimer.isActive()) {
        m_saveTimer.start();
    }
}

void SettingsModel::setDodge(bool v)
{
    if (m_c.dodge != v) {
        m_c.dodge = v;
        Q_EMIT changed();
        m_saveTimer.start();
    }
}

void SettingsModel::setTrueGlass(bool v)
{
    if (m_c.trueGlass != v) {
        m_c.trueGlass = v;
        Q_EMIT changed();
        m_saveTimer.start();
    }
}

void SettingsModel::setScreen(const QString &v)
{
    if (m_c.screen != v) {
        m_c.screen = v;
        Q_EMIT changed();
        m_saveTimer.start();
    }
}

void SettingsModel::resetToDefaults()
{
    // look, zoom and visibility only: where the dock lives (monitor) and what is pinned stay
    PierConfig d;
    d.screen = m_c.screen;
    d.launchers = m_c.launchers;
    d.noGrouping = m_c.noGrouping;
    m_c = d;
    Q_EMIT changed();
    save();
}

void SettingsModel::save()
{
    m_saveTimer.stop();
    KConfigGroup group = m_config->group(QStringLiteral("General"));
    m_c.saveAppearance(group, true);
    m_config->sync(); // the change notification goes out here
}

} // namespace pier
