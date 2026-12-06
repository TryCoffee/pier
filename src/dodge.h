// SPDX-License-Identifier: GPL-3.0-or-later
// Pier: "dodge windows". The dock steps out of the way when a window covers its spot and comes
// back when the spot is free, when the pointer pushes against the screen edge under it, while a
// menu or a drag is in progress, or when an app asks for attention.
#pragma once

namespace pier {

struct DodgeInputs {
    bool enabled = false;       // visibility mode "dodge" (else the dock is always shown)
    bool overlapped = false;    // a window on this screen/desktop/activity covers the dock's spot
    bool pointerInside = false; // the pointer is on the dock (or on the edge strip while hidden)
    bool holdOpen = false;      // a context menu is open or an icon is being dragged
    bool attention = false;     // an app demands attention
};

// Showing is immediate; DockBackend delays hiding so the dock doesn't flicker.
constexpr bool dodgeWantsShown(const DodgeInputs &in)
{
    return !in.enabled || !in.overlapped || in.pointerInside || in.holdOpen || in.attention;
}

} // namespace pier
