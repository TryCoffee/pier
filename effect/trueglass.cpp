// SPDX-License-Identifier: GPL-3.0-or-later
#include "trueglass.h"

#include <core/rendertarget.h>
#include <core/renderviewport.h>
#include <effect/effecthandler.h>
#include <opengl/glshadermanager.h>

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusServiceWatcher>
#include <QMatrix4x4>
#include <QVector2D>

#include <algorithm>

using namespace KWin;

namespace Pier
{
namespace
{
// the look, in logical pixels where it is a length
constexpr int kIterations = 3; // blur levels, each half the size of the one before
constexpr float kOffset = 2.2f; // Kawase tap distance
constexpr double kMargin = 36.0; // backdrop beyond the shelf the rim samples from (>= strength + blur reach)
constexpr float kEdge = 16.0f; // width of the refracting rim
constexpr float kStrength = 16.0f; // displacement at the very rim
constexpr float kFringe = 0.18f; // colour separation in the rim
constexpr float kFrost = 0.7f; // how much of the blurred backdrop shows (the rest is sharp)
constexpr float kSaturation = 1.25f;
constexpr float kRim = 1.0f; // specular edge line

QSize levelSize(const Rect &r, int level)
{
    return QSize(std::max(1, r.width() >> level), std::max(1, r.height() >> level));
}

const QString kPath = QStringLiteral("/PierTrueGlass");
const QString kInterface = QStringLiteral("io.github.trycoffee.Pier.TrueGlass");

// KWin announces no effect loading or unloading, so the effect says it itself (Pier listens)
void announce(const QString &signal)
{
    QDBusConnection::sessionBus().send(QDBusMessage::createSignal(kPath, kInterface, signal));
}
} // namespace

TrueGlassEffect::TrueGlassEffect()
{
    const auto load = [](Pass &pass, const char *fragment) {
        pass.shader = ShaderManager::instance()->generateShaderFromFile(ShaderTrait::MapTexture,
                                                                         QStringLiteral(":/effects/pier_trueglass/shaders/vertex.vert"),
                                                                         QStringLiteral(":/effects/pier_trueglass/shaders/") + QLatin1String(fragment));
        if (!pass.shader) {
            return false;
        }
        pass.mvp = pass.shader->uniformLocation("modelViewProjectionMatrix");
        pass.offset = pass.shader->uniformLocation("offset");
        pass.halfpixel = pass.shader->uniformLocation("halfpixel");
        return true;
    };
    if (!load(m_downsample, "downsample.frag") || !load(m_upsample, "upsample.frag") || !load(m_glassPass, "glass.frag")) {
        qWarning("pier_trueglass: a shader failed to load; the effect stays off");
        return;
    }
    GLShader *s = m_glassPass.shader.get();
    m_backdropSize = s->uniformLocation("backdropSize");
    m_glassRect = s->uniformLocation("glassRect");
    m_radius = s->uniformLocation("radius");
    m_edge = s->uniformLocation("edge");
    m_strength = s->uniformLocation("strength");
    m_fringe = s->uniformLocation("fringe");
    m_saturation = s->uniformLocation("saturation");
    m_tint = s->uniformLocation("tint");
    m_rim = s->uniformLocation("rim");
    m_frost = s->uniformLocation("frost");
    m_sharpUnit = s->uniformLocation("sharpUnit");
    m_valid = true;

    // a client that goes away without clearGlass (crash, kill) loses its glass
    m_watcher = new QDBusServiceWatcher(this);
    m_watcher->setConnection(QDBusConnection::sessionBus());
    m_watcher->setWatchMode(QDBusServiceWatcher::WatchForUnregistration);
    connect(m_watcher, &QDBusServiceWatcher::serviceUnregistered, this, [this](const QString &service) {
        forgetService(service);
        m_pids.remove(service);
    });
    // GL objects are freed with KWin's context current, which it is not in these handlers
    connect(effects, &EffectsHandler::windowDeleted, this, [this](EffectWindow *w) {
        if (const auto it = m_buffers.find(w); it != m_buffers.end()) {
            effects->makeOpenGLContextCurrent();
            m_buffers.erase(it);
        }
    });
    connect(effects, &EffectsHandler::viewRemoved, this, [this](RenderView *view) { // e.g. a screencast ended
        for (auto &[window, views] : m_buffers) {
            if (const auto it = views.find(view); it != views.end()) {
                effects->makeOpenGLContextCurrent();
                views.erase(it);
            }
        }
    });

    QDBusConnection::sessionBus().registerObject(kPath, this, QDBusConnection::ExportScriptableSlots);
    announce(QStringLiteral("started"));
}

TrueGlassEffect::~TrueGlassEffect()
{
    if (m_valid) {
        announce(QStringLiteral("stopped"));
    }
    QDBusConnection::sessionBus().unregisterObject(kPath);
}

bool TrueGlassEffect::supported()
{
    // KWin's effect API has no stable ABI, and an effect built for one KWin can crash another. So
    // run only in the exact version this was built against: after a KWin update, until the effect
    // is rebuilt, KWin does not start it and the dock stays Frosted.
    const QString running = QCoreApplication::applicationVersion();
    if (running != QLatin1String(KWIN_PLUGIN_VERSION_STRING)) {
        qWarning("pier_trueglass: built for KWin %s but this is KWin %s; rebuild the effect to use it",
                 KWIN_PLUGIN_VERSION_STRING, qPrintable(running));
        return false;
    }
    return effects->isOpenGLCompositing() && effects->openglContext();
}

uint TrueGlassEffect::version() const
{
    return 1;
}

void TrueGlassEffect::setGlass(double x, double y, double width, double height, double radius, double red, double green,
                               double blue, double alpha)
{
    if (!calledFromDBus()) {
        return;
    }
    const QString service = message().service();
    // The bus daemon is asked once per connection (a unique name never changes owner): this is
    // called on every frame of the dock's animations, on KWin's main thread.
    auto cached = m_pids.constFind(service);
    if (cached == m_pids.cend()) {
        const auto reply = connection().interface()->servicePid(service);
        if (!reply.isValid()) {
            return;
        }
        cached = m_pids.insert(service, pid_t(reply.value()));
    }
    const pid_t pid = *cached;
    repaint(pid); // where the glass was
    Glass &glass = m_glass[pid];
    if (glass.service != service) {
        if (!glass.service.isEmpty()) {
            m_watcher->removeWatchedService(glass.service);
            m_pids.remove(glass.service);
        }
        glass.service = service;
        m_watcher->addWatchedService(service);
    }
    glass.rect = RectF(x, y, width, height);
    glass.radius = radius;
    glass.tint = QVector4D(red, green, blue, std::clamp(alpha, 0.0, 1.0));
    repaint(pid); // where it is now
}

void TrueGlassEffect::clearGlass()
{
    if (calledFromDBus()) {
        forgetService(message().service());
    }
}

void TrueGlassEffect::forgetService(const QString &service)
{
    const auto it = std::find_if(m_glass.cbegin(), m_glass.cend(), [&](const Glass &g) {
        return g.service == service;
    });
    if (it != m_glass.cend()) {
        forget(it.key());
    }
}

void TrueGlassEffect::forget(pid_t pid)
{
    const auto it = m_glass.find(pid);
    if (it == m_glass.end()) {
        return;
    }
    repaint(pid);
    m_watcher->removeWatchedService(it->service);
    m_glass.erase(it);
    bool current = false;
    for (auto b = m_buffers.begin(); b != m_buffers.end();) {
        if (b->first->pid() != pid) {
            ++b;
            continue;
        }
        if (!current) {
            effects->makeOpenGLContextCurrent();
            current = true;
        }
        b = m_buffers.erase(b);
    }
}

void TrueGlassEffect::repaint(pid_t pid)
{
    const auto it = m_glass.constFind(pid);
    if (it == m_glass.cend() || it->rect.isEmpty()) {
        return;
    }
    for (EffectWindow *w : effects->stackingOrder()) {
        if (w->pid() == pid && glassFor(w)) {
            effects->addRepaint(backdropRect(w, *it));
        }
    }
}

const TrueGlassEffect::Glass *TrueGlassEffect::glassFor(const EffectWindow *w) const
{
    // Only the dock surface itself: a layer-shell window, so it is neither movable nor focusable.
    // Its menus and tooltips are popups, and a dialog it opens (Empty Trash) is a movable,
    // focusable toplevel: none of them get glass.
    if (w->isPopupWindow() || w->isDeleted() || w->isMovable() || w->acceptsFocus()) {
        return nullptr;
    }
    const auto it = m_glass.constFind(w->pid());
    return (it == m_glass.cend() || it->rect.isEmpty()) ? nullptr : &*it;
}

Rect TrueGlassEffect::backdropRect(const EffectWindow *w, const Glass &glass) const
{
    const RectF r = glass.rect.translated(w->pos());
    return RectF(r.x() - kMargin, r.y() - kMargin, r.width() + 2 * kMargin, r.height() + 2 * kMargin).rounded();
}

bool TrueGlassEffect::isActive() const
{
    return m_valid && !m_glass.isEmpty() && !effects->isScreenLocked();
}

void TrueGlassEffect::prePaintScreen(ScreenPrePaintData &data)
{
    m_currentView = data.view;
    effects->prePaintScreen(data);

    // The rim samples backdrop beyond the part being repainted, and outside the repaint the back
    // buffer may still hold last frame's glass. So when any of it is repainted, repaint all of it.
    for (EffectWindow *w : effects->stackingOrder()) {
        if (const Glass *glass = glassFor(w)) {
            const Rect area = backdropRect(w, *glass);
            if (data.paint.intersects(area)) {
                data.paint |= area;
            }
        }
    }
}

void TrueGlassEffect::prePaintWindow(RenderView *view, EffectWindow *w, WindowPrePaintData &data)
{
    effects->prePaintWindow(view, w, data);
    if (glassFor(w)) {
        data.setTranslucent(); // so KWin paints what is behind it
    }
}

bool TrueGlassEffect::drawWindow(const RenderTarget &renderTarget, const RenderViewport &viewport, EffectWindow *w, int mask,
                                 const Region &deviceRegion, WindowPaintData &data)
{
    const Glass *glass = glassFor(w);
    const bool plain = !(mask & PAINT_WINDOW_TRANSFORMED) && data.xScale() == 1.0 && data.yScale() == 1.0
        && data.xTranslation() == 0.0 && data.yTranslation() == 0.0;
    if (glass && m_valid && plain) {
        paintGlass(renderTarget, viewport, w, *glass, deviceRegion);
    }
    return effects->drawWindow(renderTarget, viewport, w, mask, deviceRegion, data);
}

void TrueGlassEffect::paintGlass(const RenderTarget &renderTarget, const RenderViewport &viewport, EffectWindow *w,
                                 const Glass &glass, const Region &deviceRegion)
{
    // the backdrop: the shelf plus a margin, on this output only (logical, global)
    const Rect backdrop = backdropRect(w, glass).intersected(viewport.renderRect().rounded());
    if (backdrop.isEmpty()) {
        return;
    }
    const double scale = viewport.scale();
    const Rect scaledBackdrop = backdrop.scaled(scale).rounded();
    const Rect deviceBackdrop = viewport.mapToDeviceCoordinates(RectF(backdrop)).rounded();
    const RectF shelf = glass.rect.translated(w->pos()).translated(-QPointF(backdrop.topLeft())).scaled(scale);
    const RectF bounds(0, 0, scaledBackdrop.width(), scaledBackdrop.height());

    // what to draw on screen: the shelf, cut to what is being repainted (backdrop-local, scaled)
    QList<RectF> shape;
    if (deviceRegion != Region::infinite()) {
        for (const Rect &clip : deviceRegion.rects()) {
            const RectF piece = RectF(clip).translated(-QPointF(deviceBackdrop.topLeft())).intersected(shelf).intersected(bounds);
            if (!piece.isEmpty()) {
                shape.append(piece);
            }
        }
    } else if (const RectF piece = shelf.intersected(bounds); !piece.isEmpty()) {
        shape.append(piece);
    }
    if (shape.isEmpty()) {
        return;
    }

    // offscreen buffers: level 0 is the copied backdrop, 1..n the blur levels
    Buffers &buffers = m_buffers[w][m_currentView];
    const GLenum format = renderTarget.texture() ? renderTarget.texture()->internalFormat() : GL_RGBA8;
    if (buffers.textures.size() != size_t(kIterations + 1) || buffers.textures[0]->size() != levelSize(backdrop, 0)
        || buffers.textures[0]->internalFormat() != format) {
        buffers.textures.clear();
        buffers.framebuffers.clear();
        for (int i = 0; i <= kIterations; ++i) {
            auto texture = GLTexture::allocate(format, levelSize(backdrop, i));
            if (!texture) {
                buffers.textures.clear();
                buffers.framebuffers.clear();
                return;
            }
            texture->setFilter(GL_LINEAR);
            texture->setWrapMode(GL_CLAMP_TO_EDGE);
            auto framebuffer = std::make_unique<GLFramebuffer>(texture.get());
            if (!framebuffer->valid()) {
                buffers.textures.clear();
                buffers.framebuffers.clear();
                return;
            }
            buffers.textures.push_back(std::move(texture));
            buffers.framebuffers.push_back(std::move(framebuffer));
        }
    }

    // everything below this window in the backdrop was painted this frame (see prePaintScreen)
    buffers.framebuffers[0]->blitFromRenderTarget(renderTarget, viewport, backdrop, Rect(0, 0, backdrop.width(), backdrop.height()));

    // geometry: 6 vertices for the offscreen passes (logical, whole backdrop), then the on-screen pieces
    GLVertexBuffer *vbo = GLVertexBuffer::streamingBuffer();
    vbo->reset();
    vbo->setAttribLayout(std::span(GLVertexBuffer::GLVertex2DLayout), sizeof(GLVertex2D));
    const int screenVertices = int(shape.size()) * 6;
    const auto mapped = vbo->map<GLVertex2D>(6 + screenVertices);
    if (!mapped) {
        return;
    }
    auto map = *mapped;
    size_t k = 0;
    const auto quad = [&](float x0, float y0, float x1, float y1, float u0, float v0, float u1, float v1) {
        map[k++] = GLVertex2D{QVector2D(x0, y0), QVector2D(u0, v0)};
        map[k++] = GLVertex2D{QVector2D(x1, y1), QVector2D(u1, v1)};
        map[k++] = GLVertex2D{QVector2D(x0, y1), QVector2D(u0, v1)};
        map[k++] = GLVertex2D{QVector2D(x0, y0), QVector2D(u0, v0)};
        map[k++] = GLVertex2D{QVector2D(x1, y0), QVector2D(u1, v0)};
        map[k++] = GLVertex2D{QVector2D(x1, y1), QVector2D(u1, v1)};
    };
    quad(0, 0, backdrop.width(), backdrop.height(), 0, 1, 1, 0);
    for (const RectF &r : shape) {
        quad(r.left(), r.top(), r.right(), r.bottom(), r.left() / bounds.width(), 1.0 - r.top() / bounds.height(),
             r.right() / bounds.width(), 1.0 - r.bottom() / bounds.height());
    }
    vbo->unmap();
    vbo->bindArrays();

    // dual Kawase blur, as in KWin's blur effect: down to the smallest level, back up to level 1
    QMatrix4x4 offscreen;
    offscreen.ortho(QRectF(0.0, 0.0, backdrop.width(), backdrop.height()));
    ShaderManager::instance()->pushShader(m_downsample.shader.get());
    m_downsample.shader->setUniform(m_downsample.mvp, offscreen);
    m_downsample.shader->setUniform(m_downsample.offset, kOffset);
    for (int i = 1; i <= kIterations; ++i) {
        GLTexture *read = buffers.textures[i - 1].get();
        m_downsample.shader->setUniform(m_downsample.halfpixel, QVector2D(0.5f / read->width(), 0.5f / read->height()));
        read->bind();
        GLFramebuffer::pushFramebuffer(buffers.framebuffers[i].get());
        vbo->draw(GL_TRIANGLES, 0, 6);
    }
    ShaderManager::instance()->popShader();
    ShaderManager::instance()->pushShader(m_upsample.shader.get());
    m_upsample.shader->setUniform(m_upsample.mvp, offscreen);
    m_upsample.shader->setUniform(m_upsample.offset, kOffset);
    for (int i = kIterations; i > 1; --i) {
        GLFramebuffer::popFramebuffer(); // now drawing into level i - 1
        GLTexture *read = buffers.textures[i].get();
        m_upsample.shader->setUniform(m_upsample.halfpixel, QVector2D(0.5f / read->width(), 0.5f / read->height()));
        read->bind();
        vbo->draw(GL_TRIANGLES, 0, 6);
    }
    ShaderManager::instance()->popShader();
    GLFramebuffer::popFramebuffer(); // back to the screen

    // the glass, on screen
    GLShader *s = m_glassPass.shader.get();
    ShaderManager::instance()->pushShader(s);
    QMatrix4x4 projection = viewport.projectionMatrix();
    projection.translate(scaledBackdrop.x(), scaledBackdrop.y());
    GLTexture *blurred = buffers.textures[1].get();
    s->setUniform(m_glassPass.mvp, projection);
    s->setUniform(m_glassPass.offset, kOffset);
    s->setUniform(m_glassPass.halfpixel, QVector2D(0.5f / blurred->width(), 0.5f / blurred->height()));
    s->setUniform(m_backdropSize, QVector2D(bounds.width(), bounds.height()));
    s->setUniform(m_glassRect, QVector4D(shelf.x(), shelf.y(), shelf.width(), shelf.height()));
    s->setUniform(m_radius, float(glass.radius * scale));
    s->setUniform(m_edge, float(kEdge * scale));
    s->setUniform(m_strength, float(kStrength * scale));
    s->setUniform(m_fringe, kFringe);
    s->setUniform(m_saturation, kSaturation);
    s->setUniform(m_tint, glass.tint);
    s->setUniform(m_rim, kRim);
    s->setUniform(m_frost, kFrost);
    s->setUniform(m_sharpUnit, 1);
    glActiveTexture(GL_TEXTURE1);
    buffers.textures[0]->bind(); // the sharp copy
    glActiveTexture(GL_TEXTURE0);
    blurred->bind();
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_FALSE); // the render target may have no alpha to write
    vbo->draw(GL_TRIANGLES, 6, screenVertices);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glDisable(GL_BLEND);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, 0);
    glActiveTexture(GL_TEXTURE0);
    ShaderManager::instance()->popShader();

    vbo->unbindArrays();
}

} // namespace Pier
