// SPDX-License-Identifier: GPL-3.0-or-later
#include "pierconfig.h"

#include <KConfigGroup>

#include <algorithm>

namespace pier {

QStringList PierConfig::defaultLaunchers()
{
    // Plasma's own task manager defaults: the user's preferred file manager and browser (resolved by
    // the task model), plus a terminal and System Settings. Pinning changes the list in pierrc.
    return {
        QStringLiteral("preferred://filemanager"),
        QStringLiteral("preferred://browser"),
        QStringLiteral("applications:org.kde.konsole.desktop"),
        QStringLiteral("applications:systemsettings.desktop"),
    };
}

PierConfig PierConfig::load(const KConfigGroup &g)
{
    const PierConfig d;
    PierConfig c;
    // clamp everything: a hand-edited file must not be able to break the layout
    c.iconSize = std::clamp(g.readEntry("iconSize", d.iconSize), 24.0, 128.0);
    c.spacing = std::clamp(g.readEntry("spacing", d.spacing), 0.0, 40.0);
    c.maxScale = std::clamp(g.readEntry("maxScale", d.maxScale), 1.0, 3.0);
    c.reach = std::clamp(g.readEntry("reach", d.reach), 1.0, 6.0);
    c.capsulePadding = std::clamp(g.readEntry("capsulePadding", d.capsulePadding), 2.0, 24.0);
    c.bottomMargin = std::clamp(g.readEntry("bottomMargin", d.bottomMargin), 0.0, 40.0);
    c.shelfOpacity = std::clamp(g.readEntry("shelfOpacity", d.shelfOpacity), 0.0, 1.0);
    c.dodge = g.readEntry("visibility", QStringLiteral("dodge")) != QLatin1String("always");
    c.trueGlass = g.readEntry("shelfStyle", QStringLiteral("frosted")) == QLatin1String("glass");
    c.screen = g.readEntry("screen", QString());
    c.launchers = g.readEntry("launchers", defaultLaunchers());
    c.noGrouping = g.readEntry("noGrouping", QStringList());
    return c;
}

void PierConfig::saveAppearance(KConfigGroup &g, bool notify) const
{
    const KConfigBase::WriteConfigFlags flags = notify ? (KConfigBase::Normal | KConfigBase::Notify) : KConfigBase::Normal;
    g.writeEntry("iconSize", iconSize, flags);
    g.writeEntry("spacing", spacing, flags);
    g.writeEntry("maxScale", maxScale, flags);
    g.writeEntry("reach", reach, flags);
    g.writeEntry("capsulePadding", capsulePadding, flags);
    g.writeEntry("bottomMargin", bottomMargin, flags);
    g.writeEntry("shelfOpacity", shelfOpacity, flags);
    g.writeEntry("visibility", dodge ? QStringLiteral("dodge") : QStringLiteral("always"), flags);
    g.writeEntry("shelfStyle", trueGlass ? QStringLiteral("glass") : QStringLiteral("frosted"), flags);
    g.writeEntry("screen", screen, flags);
}

} // namespace pier
