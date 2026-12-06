// SPDX-License-Identifier: GPL-3.0-or-later
// Pier: per-frame dock geometry. Owns the animated state (hover amount, smoothed cursor,
// slot widths) and evaluates the pure Fisheye mapping once per frame.
#pragma once

#include "zoommath.h"

#include <QHash>
#include <QList>
#include <QObject>
#include <QRectF>
#include <QString>

namespace pier {

class DockLayout : public QObject
{
    Q_OBJECT
    Q_PROPERTY(int frame READ frame NOTIFY frameChanged)
    Q_PROPERTY(bool animating READ animating NOTIFY animatingChanged)
    Q_PROPERTY(qreal iconSize READ iconSize NOTIFY paramsChanged)
    Q_PROPERTY(qreal maxScale READ maxScale NOTIFY paramsChanged)
    Q_PROPERTY(qreal pitch READ pitch NOTIFY paramsChanged)
    Q_PROPERTY(qreal hoverAmount READ hoverAmount NOTIFY frameChanged)
    Q_PROPERTY(qreal contentLeft READ contentLeft NOTIFY frameChanged)
    Q_PROPERTY(qreal contentRight READ contentRight NOTIFY frameChanged)
    Q_PROPERTY(QString hoveredKey READ hoveredKey NOTIFY frameChanged)
    Q_PROPERTY(qreal hideOffset READ hideOffset NOTIFY frameChanged)

public:
    struct SlotSpec {
        QString key;
        double weight = 1.0; // rest width in pitches: 1 for an icon, less for a divider
        bool isIcon = true;
    };

    struct SlotGeometry {
        double left = 0;     // left edge of the icon (or the divider's centre line)
        double size = 0;     // icon side length, px
        double center = 0;
        double presence = 1; // 0..1 while a slot is appearing/disappearing
        bool isIcon = true;
    };

    explicit DockLayout(const ZoomParams &params, QObject *parent = nullptr);

    // The model side: the slots in order. Unknown keys appear (growing in), missing keys
    // shrink out, kept keys keep their animated state.
    void setSlots(const QList<SlotSpec> &slots);
    // settings window: new sizes/zoom, applied live
    void setParams(const ZoomParams &params);

    Q_INVOKABLE void setViewWidth(qreal width);
    Q_INVOKABLE void pointerMoved(qreal x);
    Q_INVOKABLE void pointerLeft();
    // dodge: slide the dock out of view (true) or back (false)
    void setHidden(bool hidden);
    void setSlideDistance(double px) { m_slideDistance = px; }
    // Called once per rendered frame while animating; dt in seconds.
    Q_INVOKABLE void advance(qreal dt);

    Q_INVOKABLE qreal slotLeft(const QString &key) const;
    Q_INVOKABLE qreal slotSize(const QString &key) const;
    Q_INVOKABLE qreal slotCenter(const QString &key) const;
    Q_INVOKABLE qreal slotPresence(const QString &key) const;
    Q_INVOKABLE QString keyAt(qreal x) const;

    int frame() const { return m_frame; }
    bool animating() const { return m_animating; }
    qreal iconSize() const { return m_params.iconSize; }
    qreal pitch() const { return m_params.iconSize + m_params.spacing; }
    qreal maxScale() const { return m_params.maxScale; }
    qreal hoverAmount() const { return m_h; }
    qreal contentLeft() const { return m_contentLeft; }
    qreal contentRight() const { return m_contentRight; }
    QString hoveredKey() const { return m_hoveredKey; }
    bool pointerInside() const { return m_hovered; }
    bool hiddenTarget() const { return m_hideTarget > 0.5; }
    double hideAmount() const { return m_hide; }        // 0 shown .. 1 fully hidden
    qreal hideOffset() const { return m_hide * m_slideDistance; }
    double restRight() const;                            // rest extent, for overlap tests
    const QHash<QString, SlotGeometry> &geometry() const { return m_geometry; }

    // Test hooks: deterministic stepping without a window.
    double restCoordinate() const { return m_u; }
    double restLeft() const;

Q_SIGNALS:
    void frameChanged();
    void animatingChanged();
    void pointerInsideChanged();
    void paramsChanged();

private:
    struct Slot {
        QString key;
        double restWeight; // the full weight once present
        double presence;   // animated 0..1
        double target;     // 0 (leaving) or 1
        bool isIcon;
    };

    double totalRestWidth() const; // in pitches
    void compute();
    void setAnimating(bool on);

    ZoomParams m_params;
    QList<Slot> m_slots;
    QHash<QString, SlotGeometry> m_geometry;

    double m_viewWidth = 0;
    bool m_hovered = false;
    double m_cursorX = 0;
    double m_h = 0;      // hover amount
    double m_hVel = 0;   // its spring velocity
    double m_u = 0;      // smoothed rest coordinate under the cursor
    double m_contentLeft = 0;
    double m_contentRight = 0;
    QString m_hoveredKey;
    bool m_animating = false;
    int m_frame = 0;
    double m_hide = 0;          // animated hide amount
    double m_hideTarget = 0;
    double m_slideDistance = 0;
};

} // namespace pier
