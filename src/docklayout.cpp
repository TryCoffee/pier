// SPDX-License-Identifier: GPL-3.0-or-later
#include "docklayout.h"

#include <algorithm>
#include <cmath>

namespace pier {

namespace {
constexpr double kHoverOmega = 22.0;     // spring stiffness of the hover amount (rad/s): settles in ~0.25 s
constexpr double kCursorTau = 0.010;     // cursor smoothing time constant (s): evens out event timing
constexpr double kPresenceTau = 0.085;   // slot grow/shrink time constant (s)
constexpr double kMaxDt = 0.05;          // a stalled frame never turns into a jump
constexpr double kHideTau = 0.055;       // dodge slide time constant (s): out of view in ~0.25 s
}

DockLayout::DockLayout(const ZoomParams &params, QObject *parent)
    : QObject(parent)
    , m_params(params)
{
}

double DockLayout::totalRestWidth() const
{
    double sum = 0;
    for (const Slot &s : m_slots) {
        sum += s.restWeight * s.presence;
    }
    return sum;
}

double DockLayout::restRight() const
{
    return restLeft() + totalRestWidth() * (m_params.iconSize + m_params.spacing);
}

void DockLayout::setHidden(bool hidden)
{
    const double target = hidden ? 1.0 : 0.0;
    if (m_hideTarget != target) {
        m_hideTarget = target;
        setAnimating(true);
    }
}

double DockLayout::restLeft() const
{
    const double p = m_params.iconSize + m_params.spacing;
    return (m_viewWidth - totalRestWidth() * p) / 2.0;
}

void DockLayout::setSlots(const QList<SlotSpec> &specs)
{
    // Titles and other row data change all the time: ignore anything that keeps the same slots.
    QList<const Slot *> present;
    for (const Slot &s : std::as_const(m_slots)) {
        if (s.target > 0.0) {
            present.append(&s);
        }
    }
    if (present.size() == specs.size()) {
        bool same = true;
        for (int i = 0; i < specs.size() && same; ++i) {
            same = present[i]->key == specs[i].key && present[i]->restWeight == specs[i].weight;
        }
        if (same) {
            return;
        }
    }

    // Merge by key, keeping animated state. A slot that left and comes back reuses its entry.
    QList<Slot> next;
    next.reserve(specs.size() + m_slots.size());
    QHash<QString, int> wanted;
    for (int i = 0; i < specs.size(); ++i) {
        wanted.insert(specs[i].key, i);
    }

    // Walk the old list; leaving slots stay where they were so their neighbours close in smoothly.
    int si = 0;
    for (const Slot &old : std::as_const(m_slots)) {
        if (!wanted.contains(old.key)) {
            Slot leaving = old;
            leaving.target = 0.0;
            next.append(leaving);
            continue;
        }
        // emit all new specs that come before this kept one
        const int at = wanted.value(old.key);
        for (; si <= at && si < specs.size(); ++si) {
            const SlotSpec &spec = specs[si];
            const auto it = std::find_if(m_slots.cbegin(), m_slots.cend(), [&](const Slot &s) {
                return s.key == spec.key;
            });
            Slot s{spec.key, spec.weight, 0.0, 1.0, spec.isIcon};
            if (it != m_slots.cend()) {
                s.presence = it->presence;
            }
            next.append(s);
        }
    }
    for (; si < specs.size(); ++si) {
        const SlotSpec &spec = specs[si];
        const auto it = std::find_if(m_slots.cbegin(), m_slots.cend(), [&](const Slot &s) {
            return s.key == spec.key;
        });
        Slot s{spec.key, spec.weight, 0.0, 1.0, spec.isIcon};
        if (it != m_slots.cend()) {
            s.presence = it->presence;
        }
        next.append(s);
    }
    // the very first population appears at once (no grow-in animation at startup)
    if (m_slots.isEmpty()) {
        for (Slot &s : next) {
            s.presence = 1.0;
        }
    }
    m_slots = next;
    compute();
    setAnimating(true);
}

void DockLayout::setParams(const ZoomParams &params)
{
    m_params = params;
    Q_EMIT paramsChanged();
    compute();
    setAnimating(true);
}

void DockLayout::setViewWidth(qreal width)
{
    if (qFuzzyCompare(m_viewWidth, width)) {
        return;
    }
    m_viewWidth = width;
    compute();
}

void DockLayout::pointerMoved(qreal x)
{
    m_cursorX = x;
    if (!m_hovered) {
        m_hovered = true;
        Q_EMIT pointerInsideChanged();
        // entering: the zoom is still ~0, so the cursor coordinate may jump straight there
        if (m_h < 0.02) {
            const double p = m_params.iconSize + m_params.spacing;
            m_u = std::clamp((x - restLeft()) / p, 0.0, totalRestWidth());
        }
    }
    setAnimating(true);
}

void DockLayout::pointerLeft()
{
    if (m_hovered) {
        m_hovered = false;
        Q_EMIT pointerInsideChanged();
    }
    setAnimating(true);
}

void DockLayout::advance(qreal dtIn)
{
    const double dt = std::clamp(double(dtIn), 0.0, kMaxDt);
    const double p = m_params.iconSize + m_params.spacing;

    // hover amount: critically damped spring toward 0 or 1 (no overshoot)
    const double target = m_hovered ? 1.0 : 0.0;
    const double acc = kHoverOmega * kHoverOmega * (target - m_h) - 2.0 * kHoverOmega * m_hVel;
    m_hVel += acc * dt;
    m_h += m_hVel * dt;
    if (m_h < 0.0) {
        m_h = 0.0;
        m_hVel = std::max(0.0, m_hVel);
    } else if (m_h > 1.0) {
        m_h = 1.0;
        m_hVel = std::min(0.0, m_hVel);
    }
    bool settled = std::abs(target - m_h) < 1e-4 && std::abs(m_hVel) < 1e-3;
    if (settled) {
        m_h = target;
        m_hVel = 0.0;
    }

    // cursor, measured on the REST layout (the zoom never moves the rest layout)
    if (m_hovered) {
        const double ut = std::clamp((m_cursorX - restLeft()) / p, 0.0, totalRestWidth());
        if (m_h < 0.02) {
            m_u = ut;
        } else {
            m_u += (ut - m_u) * (1.0 - std::exp(-dt / kCursorTau));
        }
        if (std::abs(ut - m_u) > 1e-4) {
            settled = false;
        }
    }

    // dodge slide
    m_hide += (m_hideTarget - m_hide) * (1.0 - std::exp(-dt / kHideTau));
    if (std::abs(m_hideTarget - m_hide) < 1e-3) {
        m_hide = m_hideTarget;
    } else {
        settled = false;
    }

    // slots growing in / shrinking out
    const double a = 1.0 - std::exp(-dt / kPresenceTau);
    for (Slot &s : m_slots) {
        s.presence += (s.target - s.presence) * a;
        if (std::abs(s.target - s.presence) < 1e-3) {
            s.presence = s.target;
        } else {
            settled = false;
        }
    }
    m_slots.erase(std::remove_if(m_slots.begin(), m_slots.end(), [](const Slot &s) {
                      return s.target == 0.0 && s.presence == 0.0;
                  }),
                  m_slots.end());

    compute();
    // keep ticking while the pointer is over the dock: it may move at any time
    setAnimating(!settled || m_hovered);
}

void DockLayout::compute()
{
    const Fisheye fe(m_params, restLeft(), m_u, m_h);
    m_geometry.clear();
    double c = 0.0;
    QString hovered;
    for (const Slot &s : std::as_const(m_slots)) {
        const double w = s.restWeight * s.presence;
        const double x0 = fe.x(c);
        const double x1 = fe.x(c + w);
        SlotGeometry g;
        g.isIcon = s.isIcon;
        g.presence = s.presence;
        if (s.isIcon) {
            g.size = m_params.iconSize * s.presence * fe.scale(c, c + w);
            g.left = x0 + (x1 - x0 - g.size) / 2.0; // spacing split evenly on both sides
        } else {
            g.size = 0;
            g.left = (x0 + x1) / 2.0;
        }
        g.center = (x0 + x1) / 2.0;
        m_geometry.insert(s.key, g);
        if (m_h > 0.0 && s.isIcon && s.target > 0.0 && m_u >= c && m_u < c + w) {
            hovered = s.key;
        }
        c += w;
    }
    m_contentLeft = fe.x(0.0);
    m_contentRight = fe.x(c);
    m_hoveredKey = m_hovered ? hovered : QString();
    ++m_frame;
    Q_EMIT frameChanged();
}

void DockLayout::setAnimating(bool on)
{
    if (m_animating != on) {
        m_animating = on;
        Q_EMIT animatingChanged();
    }
}

qreal DockLayout::slotLeft(const QString &key) const
{
    return m_geometry.value(key).left;
}

qreal DockLayout::slotSize(const QString &key) const
{
    return m_geometry.value(key).size;
}

qreal DockLayout::slotCenter(const QString &key) const
{
    return m_geometry.value(key).center;
}

qreal DockLayout::slotPresence(const QString &key) const
{
    return m_geometry.value(key).presence;
}

QString DockLayout::keyAt(qreal x) const
{
    for (auto it = m_geometry.cbegin(); it != m_geometry.cend(); ++it) {
        if (it->isIcon && x >= it->left - m_params.spacing / 2.0 && x < it->left + it->size + m_params.spacing / 2.0) {
            return it.key();
        }
    }
    return {};
}

} // namespace pier
