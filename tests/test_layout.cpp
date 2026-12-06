// SPDX-License-Identifier: GPL-3.0-or-later
// The zoom's guarantees, checked numerically. If one of these fails, the dock can shake.
#include "docklayout.h"
#include "dodge.h"
#include "zoommath.h"

#include <QRandomGenerator>
#include <QTest>

#include <cmath>

using namespace pier;

class TestLayout : public QObject
{
    Q_OBJECT

    static ZoomParams params()
    {
        return ZoomParams{48.0, 6.0, 1.8, 2.6};
    }

    // N icons plus a divider and the trash, like the real dock
    static QList<DockLayout::SlotSpec> makeSlots(int icons)
    {
        QList<DockLayout::SlotSpec> s;
        for (int i = 0; i < icons; ++i) {
            s.append({QStringLiteral("app%1").arg(i), 1.0, true});
        }
        s.append({QStringLiteral("::divider"), 0.42, false});
        s.append({QStringLiteral("::trash"), 1.0, true});
        return s;
    }

    static QList<double> lefts(const DockLayout &l, int icons)
    {
        QList<double> out;
        for (int i = 0; i < icons; ++i) {
            out.append(l.slotLeft(QStringLiteral("app%1").arg(i)));
        }
        out.append(l.slotLeft(QStringLiteral("::trash")));
        return out;
    }

private Q_SLOTS:
    void restLayoutWhenNotHovered()
    {
        const Fisheye fe(params(), 100.0, 3.3, 0.0);
        for (double r = 0; r <= 12; r += 0.25) {
            QCOMPARE(fe.x(r), 100.0 + r * 54.0);
        }
    }

    void pointUnderCursorNeverMoves()
    {
        auto *rng = QRandomGenerator::global();
        for (int n = 0; n < 2000; ++n) {
            const double u = rng->generateDouble() * 12.0;
            const double h = rng->generateDouble();
            const Fisheye fe(params(), 37.0, u, h);
            QVERIFY(std::abs(fe.x(u) - (37.0 + u * 54.0)) < 1e-9);
        }
    }

    void strictlyIncreasingSoIconsNeverOverlap()
    {
        for (double u = 0; u <= 12; u += 0.37) {
            const Fisheye fe(params(), 0.0, u, 1.0);
            double prev = fe.x(-1.0);
            for (double r = -0.99; r <= 13; r += 0.01) {
                const double x = fe.x(r);
                QVERIFY2(x > prev, qPrintable(QStringLiteral("u=%1 r=%2").arg(u).arg(r)));
                prev = x;
            }
        }
    }

    void scaleStaysWithinBounds()
    {
        for (double u = 0; u <= 12; u += 0.1) {
            const Fisheye fe(params(), 0.0, u, 1.0);
            for (int i = 0; i < 12; ++i) {
                const double s = fe.scale(i, i + 1);
                QVERIFY(s >= 1.0 - 1e-12);
                QVERIFY(s <= 1.8 + 1e-12);
            }
        }
    }

    // The anti-shake property: as the cursor sweeps right, every icon moves left or stays,
    // frame after frame. A feedback loop would show up as direction reversals here.
    void sweepMovesEveryIconOneWayOnly()
    {
        constexpr int icons = 10;
        DockLayout l(params());
        l.setViewWidth(2560);
        l.setSlots(makeSlots(icons));
        const double left = l.restLeft();
        const double right = left + (icons + 1.42) * 54.0;

        // enter and let the hover amount settle
        l.pointerMoved(left + 10);
        for (int i = 0; i < 300; ++i) {
            l.advance(1.0 / 144);
        }
        QCOMPARE(l.hoverAmount(), 1.0);

        // 1000 Hz pointer events, 144 Hz frames, cursor crossing the whole dock in 1.5 s
        QList<double> prev = lefts(l, icons);
        int frames = 0;
        double maxStep = 0;
        const double duration = 1.5;
        for (double t = 0; t < duration; t += 1.0 / 144) {
            for (int e = 0; e < 7; ++e) {
                const double tt = t + e / 1000.0;
                l.pointerMoved(left + 10 + (right - left - 20) * std::min(1.0, tt / duration));
            }
            l.advance(1.0 / 144);
            const QList<double> now = lefts(l, icons);
            for (int i = 0; i < now.size(); ++i) {
                QVERIFY2(now[i] <= prev[i] + 1e-9,
                         qPrintable(QStringLiteral("icon %1 moved right by %2 px at frame %3").arg(i).arg(now[i] - prev[i]).arg(frames)));
                maxStep = std::max(maxStep, prev[i] - now[i]);
            }
            prev = now;
            ++frames;
        }
        qInfo("sweep: %d frames, largest per-frame icon step %.2f px", frames, maxStep);
        QVERIFY(maxStep < 6.0); // smooth: no frame-to-frame leap
    }

    void enteringAndLeavingHaveNoJumps()
    {
        constexpr int icons = 10;
        DockLayout l(params());
        l.setViewWidth(2560);
        l.setSlots(makeSlots(icons));
        const QList<double> rest = lefts(l, icons);
        l.pointerMoved(l.restLeft() + 4.5 * 54.0);
        QList<double> prev = rest;
        double maxStep = 0;
        for (int i = 0; i < 200; ++i) {
            l.advance(1.0 / 144);
            const QList<double> now = lefts(l, icons);
            for (int k = 0; k < now.size(); ++k) {
                maxStep = std::max(maxStep, std::abs(now[k] - prev[k]));
            }
            prev = now;
        }
        l.pointerLeft();
        for (int i = 0; i < 300; ++i) {
            l.advance(1.0 / 144);
            const QList<double> now = lefts(l, icons);
            for (int k = 0; k < now.size(); ++k) {
                maxStep = std::max(maxStep, std::abs(now[k] - prev[k]));
            }
            prev = now;
        }
        qInfo("enter/leave: largest per-frame icon step %.2f px", maxStep);
        QVERIFY(maxStep < 4.0);
        // and it really comes back to rest, exactly
        QCOMPARE(l.hoverAmount(), 0.0);
        const QList<double> end = lefts(l, icons);
        for (int k = 0; k < end.size(); ++k) {
            QVERIFY(std::abs(end[k] - rest[k]) < 1e-6);
        }
        QVERIFY(!l.animating());
    }

    void appearingAppGrowsInInsteadOfJumping()
    {
        DockLayout l(params());
        l.setViewWidth(2560);
        l.setSlots(makeSlots(5));
        for (int i = 0; i < 50; ++i) {
            l.advance(1.0 / 144);
        }
        const double before = l.slotLeft(QStringLiteral("app0"));
        auto more = makeSlots(5);
        more.insert(5, {QStringLiteral("newapp"), 1.0, true});
        l.setSlots(more);
        // first frame after: the new slot is still ~0 wide, so nothing has jumped
        l.advance(1.0 / 144);
        QVERIFY(std::abs(l.slotLeft(QStringLiteral("app0")) - before) < 3.0);
        QVERIFY(l.slotPresence(QStringLiteral("newapp")) < 0.2);
        for (int i = 0; i < 200; ++i) {
            l.advance(1.0 / 144);
        }
        QCOMPARE(l.slotPresence(QStringLiteral("newapp")), 1.0);
        QVERIFY(std::abs(l.slotLeft(QStringLiteral("app0")) - (before - 27.0)) < 1e-3); // re-centred by half a pitch
    }

    void unchangedSlotsDoNotWakeTheAnimation()
    {
        DockLayout l(params());
        l.setViewWidth(2560);
        l.setSlots(makeSlots(5));
        for (int i = 0; i < 100; ++i) {
            l.advance(1.0 / 144);
        }
        QVERIFY(!l.animating());
        const int frame = l.frame();
        l.setSlots(makeSlots(5)); // e.g. a window title changed
        QVERIFY(!l.animating());
        QCOMPARE(l.frame(), frame);
    }

    // dodge: all 32 input combinations against the rule written out by hand
    void dodgeRuleTruthTable()
    {
        for (int bits = 0; bits < 32; ++bits) {
            DodgeInputs in;
            in.enabled = bits & 1;
            in.overlapped = bits & 2;
            in.pointerInside = bits & 4;
            in.holdOpen = bits & 8;
            in.attention = bits & 16;
            const bool hide = in.enabled && in.overlapped && !in.pointerInside && !in.holdOpen && !in.attention;
            QCOMPARE(dodgeWantsShown(in), !hide);
        }
    }

    void dodgeSlideIsMonotonicAndSettles()
    {
        DockLayout l(params());
        l.setViewWidth(2560);
        l.setSlots(makeSlots(5));
        l.setSlideDistance(80.0);
        for (int i = 0; i < 50; ++i) {
            l.advance(1.0 / 144);
        }
        QCOMPARE(l.hideOffset(), 0.0);
        l.setHidden(true);
        QVERIFY(l.animating());
        double prev = 0;
        int frames = 0;
        while (l.animating() && frames < 1000) {
            l.advance(1.0 / 144);
            QVERIFY(l.hideOffset() >= prev - 1e-12); // only ever moves down, never overshoots back
            QVERIFY(l.hideOffset() <= 80.0 + 1e-9);
            prev = l.hideOffset();
            ++frames;
        }
        QCOMPARE(l.hideOffset(), 80.0);
        qInfo("dodge: hidden after %d frames (%.0f ms at 144 Hz)", frames, frames * 1000.0 / 144);
        QVERIFY(frames * 1000.0 / 144 < 450);
        l.setHidden(false);
        while (l.animating() && frames < 2000) {
            l.advance(1.0 / 144);
            QVERIFY(l.hideOffset() <= prev + 1e-12);
            prev = l.hideOffset();
            ++frames;
        }
        QCOMPARE(l.hideOffset(), 0.0);
        QVERIFY(!l.animating());
    }

    // settings window: a new icon size/spacing re-lays the dock out at the new pitch, and settles
    void liveParamsChangeRelayouts()
    {
        DockLayout l(params());
        l.setViewWidth(2560);
        l.setSlots(makeSlots(5));
        for (int i = 0; i < 50; ++i) {
            l.advance(1.0 / 144);
        }
        const double before = l.restRight() - l.restLeft();
        l.setParams(ZoomParams{64.0, 10.0, 2.0, 3.0});
        QVERIFY(l.animating());
        for (int i = 0; i < 100; ++i) {
            l.advance(1.0 / 144);
        }
        QVERIFY(!l.animating());
        const double after = l.restRight() - l.restLeft();
        QVERIFY(std::abs(before - 6.42 * 54.0) < 1e-6); // 5 icons + divider (0.42) + trash
        QVERIFY(std::abs(after - 6.42 * 74.0) < 1e-6);
        QCOMPARE(l.slotSize(QStringLiteral("app0")), 64.0);
        QCOMPARE(l.iconSize(), 64.0);
        QCOMPARE(l.maxScale(), 2.0);
    }
};

QTEST_GUILESS_MAIN(TestLayout)
#include "test_layout.moc"
