// SPDX-License-Identifier: GPL-3.0-or-later
// Pier "True Glass": a KWin effect that draws liquid glass behind the Pier dock's shelf.
//
// Wayland never lets a client see what is behind its window, so the dock cannot bend its backdrop
// itself; the compositor can. Pier tells this effect, over D-Bus, where its shelf is
// (org.kde.KWin /PierTrueGlass, interface io.github.trycoffee.Pier.TrueGlass); for that process's
// dock surface (never its menus, tooltips or dialogs) the effect copies the backdrop, blurs it (dual Kawase, as KWin's
// blur effect does) and draws the glass shader, then lets KWin paint the window on top.
#pragma once

#include <core/rect.h>
#include <core/region.h>
#include <effect/effect.h>
#include <opengl/glutils.h>

#include <QDBusContext>
#include <QHash>
#include <QVector4D>

#include <map>
#include <memory>
#include <vector>

class QDBusServiceWatcher;

namespace Pier
{

class TrueGlassEffect : public KWin::Effect, protected QDBusContext
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "io.github.trycoffee.Pier.TrueGlass")

public:
    TrueGlassEffect();
    ~TrueGlassEffect() override;

    static bool supported();

    void prePaintScreen(KWin::ScreenPrePaintData &data) override;
    void prePaintWindow(KWin::RenderView *view, KWin::EffectWindow *w, KWin::WindowPrePaintData &data) override;
    bool drawWindow(const KWin::RenderTarget &renderTarget, const KWin::RenderViewport &viewport, KWin::EffectWindow *w, int mask,
                    const KWin::Region &deviceRegion, KWin::WindowPaintData &data) override;
    bool isActive() const override;
    bool blocksDirectScanout() const override
    {
        return false;
    }
    int requestedEffectChainPosition() const override
    {
        return 21; // just after KWin's blur
    }

public Q_SLOTS:
    // D-Bus. The caller's process is the one whose window gets the glass.
    Q_SCRIPTABLE uint version() const;
    // the shelf in the caller's window-local logical coordinates, its corner radius and a tint (0..1)
    Q_SCRIPTABLE void setGlass(double x, double y, double width, double height, double radius, double red, double green,
                               double blue, double alpha);
    Q_SCRIPTABLE void clearGlass();
    // and two signals, sent by hand: "started" when the effect loads, "stopped" when it unloads

private:
    struct Glass {
        KWin::RectF rect;
        double radius = 0;
        QVector4D tint;
        QString service; // the caller's unique bus name, to forget it when it disconnects
    };
    struct Buffers {
        std::vector<std::unique_ptr<KWin::GLTexture>> textures;
        std::vector<std::unique_ptr<KWin::GLFramebuffer>> framebuffers;
    };
    struct Pass {
        std::unique_ptr<KWin::GLShader> shader;
        int mvp = -1;
        int offset = -1;
        int halfpixel = -1;
    };

    const Glass *glassFor(const KWin::EffectWindow *w) const;
    KWin::Rect backdropRect(const KWin::EffectWindow *w, const Glass &glass) const; // logical, global
    void repaint(pid_t pid);
    void forget(pid_t pid);
    void forgetService(const QString &service);
    void paintGlass(const KWin::RenderTarget &renderTarget, const KWin::RenderViewport &viewport, KWin::EffectWindow *w,
                    const Glass &glass, const KWin::Region &deviceRegion);

    QHash<pid_t, Glass> m_glass;
    QHash<QString, pid_t> m_pids; // caller's unique bus name -> its process

    std::map<const KWin::EffectWindow *, std::map<KWin::RenderView *, Buffers>> m_buffers;
    KWin::RenderView *m_currentView = nullptr;
    QDBusServiceWatcher *m_watcher = nullptr;

    Pass m_downsample;
    Pass m_upsample;
    Pass m_glassPass;
    int m_backdropSize = -1, m_glassRect = -1, m_radius = -1, m_edge = -1, m_strength = -1, m_fringe = -1,
        m_saturation = -1, m_tint = -1, m_rim = -1, m_frost = -1, m_sharpUnit = -1;
    bool m_valid = false;
};

} // namespace Pier
