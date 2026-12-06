// SPDX-License-Identifier: GPL-3.0-or-later
// Pier: the dock's magnification, as a pure function of (cursor, hover amount).
//
// Why a pure function: a zoom that measures the cursor against icons that the zoom
// itself has resized feeds back on itself and wobbles (that was the shake in the
// widget Pier replaces). Here the cursor is measured against the REST layout, which
// the zoom never moves, so nothing can feed back.
//
// Model: the dock is a row of slots along a "rest coordinate" r measured in rest pitches
// (pitch p = iconSize + spacing). Slot i covers [c_i, c_i + w_i): w = 1 for an icon,
// less for a divider. Magnification density over r is
//
//     sigma(r) = 1 + k * bump(|r - u| / R),  bump(d) = (1 + cos(pi d)) / 2 for d < 1, else 0
//
// with u the rest coordinate under the cursor, R the reach in icons, k = (maxScale - 1) * h,
// h in [0, 1] the hover amount. Integrating gives the zoomed x of any rest coordinate,
// anchored so the point under the cursor stays under the cursor:
//
//     X(r) = restLeft + r * p + iconSize * k * (G(r - u) - R/2)
//
// where G is the bump's integral (closed form, C1-smooth). Consequences, all tested:
//   - h = 0 gives the rest layout exactly;
//   - X(u) = restLeft + u * p for every h (the hovered point never moves);
//   - X is strictly increasing in r (icons never overlap or swap);
//   - for a cursor moving right, every point moves left or stays (no back-and-forth).
#pragma once

namespace pier {

struct ZoomParams {
    double iconSize = 48.0;  // rest icon size, px
    double spacing = 6.0;    // gap between rest icons, px
    double maxScale = 1.8;   // peak magnification
    double reach = 2.6;      // bump radius, in rest icons
};

class Fisheye {
public:
    // restLeft: x of rest coordinate 0; u: rest coordinate under the cursor; h: hover amount
    Fisheye(const ZoomParams &params, double restLeft, double u, double h);

    double pitch() const { return m_p.iconSize + m_p.spacing; }
    // zoomed x of rest coordinate r
    double x(double r) const;
    // average magnification over the rest interval [a, b)
    double scale(double a, double b) const;
    // the bump's integral from -inf to t (in rest units, already centred on u)
    double G(double t) const;

private:
    ZoomParams m_p;
    double m_restLeft;
    double m_u;
    double m_k;
};

} // namespace pier
