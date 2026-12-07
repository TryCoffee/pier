// SPDX-License-Identifier: GPL-3.0-or-later
// Pier: the settings window's model and the config it writes. Runs on a throwaway config dir
// (deleted on exit), offscreen and without a session bus, so it never touches the real pierrc,
// the home directory or the running dock.
#include "pierconfig.h"
#include "plasmaversion.h"
#include "settingsmodel.h"

#include <KConfig>
#include <KConfigGroup>

#include <QFile>
#include <QGuiApplication>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

using namespace pier;

class TestSettings : public QObject
{
    Q_OBJECT

    static QString path()
    {
        return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/pierrc");
    }
    static KConfigGroup group(KConfig &c)
    {
        return c.group(QStringLiteral("General"));
    }
    static double storedIconSize()
    {
        KConfig c(QStringLiteral("pierrc")); // fresh from disk
        return group(c).readEntry("iconSize", 0.0);
    }

private Q_SLOTS:
    void init()
    {
        QFile::remove(path());
    }

    // a slider sends values faster than we want to write: the file catches up within the throttle
    void writesAfterThrottle()
    {
        SettingsModel model;
        model.setIconSize(52);
        model.setIconSize(56);
        model.setIconSize(60);
        QTRY_COMPARE_WITH_TIMEOUT(storedIconSize(), 60.0, 2000);
    }

    // Reset to Defaults: look, zoom and visibility only. The monitor and the pinned apps stay.
    void resetKeepsMonitorAndPins()
    {
        {
            KConfig c(QStringLiteral("pierrc"));
            KConfigGroup g = group(c);
            g.writeEntry("iconSize", 72.0);
            g.writeEntry("maxScale", 2.2);
            g.writeEntry("visibility", QStringLiteral("always"));
            g.writeEntry("screen", QStringLiteral("DP-2"));
            g.writeEntry("launchers", QStringList{QStringLiteral("applications:a.desktop"), QStringLiteral("applications:b.desktop")});
            c.sync();
        }
        {
            SettingsModel model;
            QCOMPARE(model.iconSize(), 72.0);
            QVERIFY(!model.dodge());
            model.resetToDefaults();
            QCOMPARE(model.iconSize(), PierConfig().iconSize);
            QCOMPARE(model.screen(), QStringLiteral("DP-2"));
        }
        KConfig c(QStringLiteral("pierrc"));
        const PierConfig after = PierConfig::load(group(c));
        const PierConfig d;
        QCOMPARE(after.iconSize, d.iconSize);
        QCOMPARE(after.maxScale, d.maxScale);
        QVERIFY(after.dodge);
        QCOMPARE(after.screen, QStringLiteral("DP-2"));
        QCOMPARE(after.launchers, (QStringList{QStringLiteral("applications:a.desktop"), QStringLiteral("applications:b.desktop")}));
    }

    // the shelf style survives a save and load, and is not part of what Reset keeps
    void shelfStyleRoundTrip()
    {
        {
            SettingsModel model;
            QVERIFY(!model.trueGlass());
            model.setTrueGlass(true);
        } // saved on destruction
        KConfig c(QStringLiteral("pierrc"));
        QCOMPARE(group(c).readEntry("shelfStyle", QString()), QStringLiteral("glass"));
        QVERIFY(PierConfig::load(group(c)).trueGlass);
        SettingsModel model;
        QVERIFY(model.trueGlass());
        model.resetToDefaults();
        QVERIFY(!model.trueGlass());
    }

    // patch releases of a Plasma series fit each other, the next series and its betas do not
    void plasmaSeriesRule()
    {
        const auto series = [](const char *v) { return plasmaSeries(QString::fromLatin1(v)); };
        QCOMPARE(series("6.8.4"), series("6.8.0"));
        QVERIFY(series("6.8.4") != series("6.7.5"));
        QVERIFY(series("6.8.4") != series("6.8.90"));
        QCOMPARE(series("6.8.90"), series("6.9.0"));
        QVERIFY(series("6.9.0") != series("7.9.0"));
        QVERIFY(series("").isNull());
        QVERIFY(series("6").isNull());
    }

    // a hand-edited pierrc cannot push the layout outside what it can draw
    void loadClampsHandEdits()
    {
        KConfig c(QStringLiteral("pierrc"));
        KConfigGroup g = group(c);
        g.writeEntry("iconSize", 1000.0);
        g.writeEntry("maxScale", 0.2);
        g.writeEntry("shelfOpacity", -3.0);
        const PierConfig p = PierConfig::load(g);
        QCOMPARE(p.iconSize, 128.0);
        QCOMPARE(p.maxScale, 1.0);
        QCOMPARE(p.shelfOpacity, 0.0);
    }
};

int main(int argc, char **argv)
{
    qputenv("QT_QPA_PLATFORM", "offscreen");
    qputenv("DBUS_SESSION_BUS_ADDRESS", "disabled:"); // KConfig's change notification goes nowhere
    const QTemporaryDir config;
    if (!config.isValid()) {
        return 1;
    }
    qputenv("XDG_CONFIG_HOME", config.path().toLocal8Bit());
    qputenv("XDG_CONFIG_DIRS", config.path().toLocal8Bit()); // no system-wide pierrc either
    QGuiApplication app(argc, argv);
    TestSettings t;
    return QTest::qExec(&t, argc, argv);
}

#include "test_settings.moc"
