// SPDX-License-Identifier: GPL-3.0-or-later
#include "zoommath.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace pier {

Fisheye::Fisheye(const ZoomParams &params, double restLeft, double u, double h)
    : m_p(params)
    , m_restLeft(restLeft)
    , m_u(u)
    , m_k((params.maxScale - 1.0) * std::clamp(h, 0.0, 1.0))
{
}

double Fisheye::G(double t) const
{
    const double R = m_p.reach;
    if (t <= -R) {
        return 0.0;
    }
    if (t >= R) {
        return R;
    }
    // integral of (1 + cos(pi y / R)) / 2 from -R to t
    return 0.5 * (t + R) + R / (2.0 * std::numbers::pi) * std::sin(std::numbers::pi * t / R);
}

double Fisheye::x(double r) const
{
    return m_restLeft + r * pitch() + m_p.iconSize * m_k * (G(r - m_u) - 0.5 * m_p.reach);
}

double Fisheye::scale(double a, double b) const
{
    if (b <= a) {
        return 1.0;
    }
    return 1.0 + m_k * (G(b - m_u) - G(a - m_u)) / (b - a);
}

} // namespace pier
