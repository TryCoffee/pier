// SPDX-License-Identifier: GPL-3.0-or-later
// Pier: the settings window's model. Each change is written to ~/.config/pierrc with KConfig's
// change notification (debounced); the running dock watches that file and applies it live.
#pragma once

#include "pierconfig.h"

#include <KSharedConfig>

#include <QObject>
#include <QStringList>
#include <QTimer>

namespace pier {

class SettingsModel : public QObject
{
    Q_OBJECT
    Q_PROPERTY(double iconSize READ iconSize WRITE setIconSize NOTIFY changed)
    Q_PROPERTY(double spacing READ spacing WRITE setSpacing NOTIFY changed)
    Q_PROPERTY(double maxScale READ maxScale WRITE setMaxScale NOTIFY changed)
    Q_PROPERTY(double reach READ reach WRITE setReach NOTIFY changed)
    Q_PROPERTY(double capsulePadding READ capsulePadding WRITE setCapsulePadding NOTIFY changed)
    Q_PROPERTY(double bottomMargin READ bottomMargin WRITE setBottomMargin NOTIFY changed)
    Q_PROPERTY(double shelfOpacity READ shelfOpacity WRITE setShelfOpacity NOTIFY changed)
    Q_PROPERTY(bool dodge READ dodge WRITE setDodge NOTIFY changed)
    Q_PROPERTY(bool trueGlass READ trueGlass WRITE setTrueGlass NOTIFY changed)
    Q_PROPERTY(bool trueGlassAvailable READ trueGlassAvailable NOTIFY trueGlassAvailableChanged)
    Q_PROPERTY(QString screen READ screen WRITE setScreen NOTIFY changed)
    Q_PROPERTY(QStringList screens READ screens CONSTANT)

public:
    explicit SettingsModel(QObject *parent = nullptr);
    ~SettingsModel() override;

    double iconSize() const { return m_c.iconSize; }
    double spacing() const { return m_c.spacing; }
    double maxScale() const { return m_c.maxScale; }
    double reach() const { return m_c.reach; }
    double capsulePadding() const { return m_c.capsulePadding; }
    double bottomMargin() const { return m_c.bottomMargin; }
    double shelfOpacity() const { return m_c.shelfOpacity; }
    bool dodge() const { return m_c.dodge; }
    bool trueGlass() const { return m_c.trueGlass; }
    bool trueGlassAvailable() const { return m_glassAvailable; }
    QString screen() const { return m_c.screen; }
    QStringList screens() const; // output names; "" = primary

    void setIconSize(double v) { set(m_c.iconSize, v); }
    void setSpacing(double v) { set(m_c.spacing, v); }
    void setMaxScale(double v) { set(m_c.maxScale, v); }
    void setReach(double v) { set(m_c.reach, v); }
    void setCapsulePadding(double v) { set(m_c.capsulePadding, v); }
    void setBottomMargin(double v) { set(m_c.bottomMargin, v); }
    void setShelfOpacity(double v) { set(m_c.shelfOpacity, v); }
    void setDodge(bool v);
    void setTrueGlass(bool v);
    void setScreen(const QString &v);

    Q_INVOKABLE void resetToDefaults();

Q_SIGNALS:
    void changed();
    void trueGlassAvailableChanged();

private Q_SLOTS:
    void checkGlass();     // ask the True Glass effect whether it is there
    void onGlassStopped(); // it announced it is unloading

private:
    void set(double &field, double value);
    void save();

    KSharedConfig::Ptr m_config;
    PierConfig m_c;
    QTimer m_saveTimer;
    bool m_glassAvailable = false; // the pier_trueglass KWin effect answers
};

} // namespace pier
