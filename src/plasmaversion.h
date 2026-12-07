// SPDX-License-Identifier: GPL-3.0-or-later
// Pier: which Plasma series a version belongs to. Plasma's task library (libtaskmanager) keeps its
// C++ interface within a series (identical headers in 6.8.0 to 6.8.4) and changes it in the next:
// a dock built for 6.7 crashes at startup in 6.8. The dock checks this before it uses the library.
#pragma once

#include <QString>
#include <QVersionNumber>

namespace pier {

// "6.8.4" -> 6.8; betas count as what they become: "6.8.90" -> 6.9. Null when there is no version.
inline QVersionNumber plasmaSeries(const QString &version)
{
    const QVersionNumber v = QVersionNumber::fromString(version);
    if (v.segmentCount() < 2) {
        return {};
    }
    return QVersionNumber(v.majorVersion(), v.minorVersion() + (v.microVersion() >= 80 ? 1 : 0));
}

} // namespace pier
