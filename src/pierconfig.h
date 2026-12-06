// SPDX-License-Identifier: GPL-3.0-or-later
// Pier: every setting in ~/.config/pierrc [General], with its default, in one place.
// The dock and the settings window both read it, so they can never disagree.
#pragma once

#include <QString>
#include <QStringList>

class KConfigGroup;

namespace pier {

struct PierConfig {
    // look and zoom
    double iconSize = 48.0;      // rest icon size, px
    double spacing = 6.0;        // gap between icons, px
    double maxScale = 1.8;       // peak magnification (1.0 = no zoom)
    double reach = 2.6;          // how many icons on each side grow with the hovered one
    double capsulePadding = 7.0; // between icons and the shelf edge, px
    double bottomMargin = 6.0;   // between the shelf and the screen edge, px
    double shelfOpacity = 0.58;  // shelf background opacity, 0..1
    bool trueGlass = false;      // "shelfStyle": glass (True Glass, drawn by the pier_trueglass KWin effect) | frosted
    // behaviour
    bool dodge = true;           // "visibility": dodge (hide under windows) | always
    QString screen;              // output name, empty = the primary screen
    QStringList launchers;       // pinned apps, in order (written by the dock itself)
    QStringList noGrouping;      // app ids whose windows are never grouped

    static PierConfig load(const KConfigGroup &group);
    // writes only the settings-window keys (launchers belong to the dock)
    void saveAppearance(KConfigGroup &group, bool notify) const;

    static QStringList defaultLaunchers();
};

} // namespace pier
