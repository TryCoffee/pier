// SPDX-License-Identifier: GPL-3.0-or-later
// Pier: the dock's model and actions. Wraps KDE's TaskManager::TasksModel (launchers +
// running windows, the same model Plasma's own task manager uses), turns its rows into
// layout slots, and does what clicks, drags and the context menu ask for.
#pragma once

#include "docklayout.h"

#include <QFileSystemWatcher>
#include <QObject>
#include <QPointer>
#include <QQuickWindow>
#include <QStringList>
#include <QTimer>

namespace TaskManager
{
class TasksModel;
class VirtualDesktopInfo;
class ActivityInfo;
}
class QMenu;
class QQuickItem;

namespace pier {

class DockBackend : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QObject *tasksModel READ tasksModelObject CONSTANT)
    Q_PROPERTY(QStringList rowKeys READ rowKeys NOTIFY rowKeysChanged)
    Q_PROPERTY(QStringList dividerKeys READ dividerKeys NOTIFY rowKeysChanged)
    Q_PROPERTY(bool trashFull READ trashFull NOTIFY trashFullChanged)
    Q_PROPERTY(qreal capsuleHeight READ capsuleHeight NOTIFY metricsChanged)
    Q_PROPERTY(qreal capsulePadding READ capsulePadding NOTIFY metricsChanged)
    Q_PROPERTY(qreal bottomMargin READ bottomMargin NOTIFY metricsChanged)
    Q_PROPERTY(qreal headroom READ headroom NOTIFY metricsChanged)
    Q_PROPERTY(qreal shelfOpacity READ shelfOpacity NOTIFY metricsChanged)
    Q_PROPERTY(bool glassActive READ glassActive NOTIFY glassActiveChanged)
    Q_PROPERTY(int draggingRow READ draggingRow NOTIFY draggingRowChanged)
    Q_PROPERTY(bool overlapped READ overlapped NOTIFY overlappedChanged)
    Q_PROPERTY(int iconEpoch READ iconEpoch NOTIFY iconEpochChanged)

public:
    struct Settings {
        QStringList launchers;
        QStringList noGrouping;       // app ids whose windows are never grouped
        double capsulePadding = 7.0;  // between icon and capsule edge, px
        double bottomMargin = 6.0;    // gap between capsule and screen edge, px
        QString screen;               // output name, empty = primary
        bool dodge = true;            // hide while a window covers the dock ("visibility=dodge")
        double shelfOpacity = 0.58;   // shelf background opacity
        bool trueGlass = false;       // "shelfStyle=glass": the pier_trueglass KWin effect draws the shelf
    };

    DockBackend(DockLayout *layout, const Settings &settings, QObject *parent = nullptr);
    ~DockBackend() override;

    static QString trashKey() { return QStringLiteral("::trash"); }

    QObject *tasksModelObject() const;
    QStringList rowKeys() const { return m_rowKeys; }
    QStringList dividerKeys() const { return m_dividerKeys; }
    bool trashFull() const { return m_trashFull; }
    qreal capsulePadding() const { return m_settings.capsulePadding; }
    qreal capsuleHeight() const;
    qreal bottomMargin() const { return m_settings.bottomMargin; }
    qreal headroom() const;
    qreal shelfOpacity() const { return m_settings.shelfOpacity; }
    bool dodge() const { return m_settings.dodge; }
    // settings window: padding, margin, opacity, visibility, grouping; applied live
    void setAppearance(const Settings &settings);
    int draggingRow() const { return m_dragRow; }
    bool overlapped() const { return m_overlapped; }
    int iconEpoch() const { return m_iconEpoch; }

    // the window the dock lives in: input region and blur follow the capsule
    void attachWindow(QQuickWindow *window);
    // the output the dock is on (overlap tests follow it); called again when the dock moves
    void setScreen(class QScreen *screen);

    Q_INVOKABLE void activate(int row, QQuickItem *delegate);
    Q_INVOKABLE void newInstance(int row);
    Q_INVOKABLE void showMenu(int row, QQuickItem *delegate, qreal x, qreal y);
    Q_INVOKABLE void openTrash();
    Q_INVOKABLE void showTrashMenu(QQuickItem *delegate, qreal x, qreal y);
    Q_INVOKABLE void showShelfMenu(QQuickItem *delegate, qreal x, qreal y);
    Q_INVOKABLE void openSettings();
    Q_INVOKABLE void publishGeometry(int row, QQuickItem *delegate);
    // drag to reorder pinned apps
    Q_INVOKABLE void beginDrag(int row);
    Q_INVOKABLE void dragTo(qreal x);
    Q_INVOKABLE void endDrag();
    // An icon looked up again in the CURRENT icon theme. QML passes iconEpoch so the binding
    // re-evaluates when the theme changes (a cached QIcon keeps its old pixmaps on screen).
    Q_INVOKABLE QVariant themed(const QVariant &icon, int epoch) const;

Q_SIGNALS:
    void rowKeysChanged();
    void trashFullChanged();
    void draggingRowChanged();
    void overlappedChanged();
    void iconEpochChanged();
    void metricsChanged();
    void glassActiveChanged();

private Q_SLOTS:
    void onIconThemeChanged();
    void checkGlass();       // ask the True Glass effect whether it is there
    void onGlassStopped();   // it announced it is unloading

private:
    void rebuildSlots();
    void updateRegions();
    // True Glass: the shelf is drawn by the pier_trueglass KWin effect, told over D-Bus where it is
    bool glassActive() const { return m_settings.trueGlass && m_glassAvailable; }
    void setGlassAvailable(bool available);
    void sendGlass(const QRectF &shelf, double radius);
    void clearGlass();
    void saveLaunchers();
    void updateTrash();
    bool isPinned(int row) const;
    void popupMenu(QMenu *menu, QQuickItem *delegate, qreal x, qreal y);
    void addSettingsAction(QMenu *menu);
    void updateOverlap();
    void evaluateDodge();
    QRect dockRectGlobal() const;

    DockLayout *m_layout;
    Settings m_settings;
    TaskManager::TasksModel *m_tasks;
    QPointer<QQuickWindow> m_window;
    QStringList m_rowKeys;
    QStringList m_dividerKeys;
    QFileSystemWatcher m_trashWatcher;
    bool m_trashFull = false;
    int m_dragRow = -1;
    QRect m_lastMask;
    QMetaObject::Connection m_screenGeometryConn;
    // dodge
    TaskManager::TasksModel *m_windows = nullptr; // windows only: current desktop, activity, screen
    TaskManager::VirtualDesktopInfo *m_desktops = nullptr;
    TaskManager::ActivityInfo *m_activities = nullptr;
    QTimer m_overlapTimer; // coalesces geometry churn
    QTimer m_hideTimer;    // hiding waits a moment, showing doesn't
    bool m_overlapped = false;
    int m_menusOpen = 0;
    int m_iconEpoch = 0;
    QTimer m_iconTimer;    // KIconLoader announces a theme switch once per icon group: act once
    bool m_glassAvailable = false; // the effect answered
    bool m_glassSent = false;      // the effect currently draws our shelf
    QRectF m_lastGlass;
    double m_lastGlassRadius = 0;
};

} // namespace pier
