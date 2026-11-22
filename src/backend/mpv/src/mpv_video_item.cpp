// SPDX-License-Identifier: LGPL-2.1-or-later
#include "cpap/backend/mpv/mpv_video_item.h"

#include "cpap/backend/mpv/mpv_player.h"
#include "cpap/core/log.h"

#include <mpv/client.h>
#include <mpv/render_gl.h>

#include <QDebug>
#include <QMetaObject>
#include <QOpenGLContext>
#include <QOpenGLFramebufferObject>
#include <QQuickWindow>

namespace cpap {

namespace {

void* glProcAddress(void*, const char* name) {
    auto* context = QOpenGLContext::currentContext();
    if (!context) return nullptr;
    return reinterpret_cast<void*>(context->getProcAddress(name));
}

} // namespace

MpvVideoItem::MpvVideoItem(QQuickItem* parent) : QQuickFramebufferObject(parent) {
    setFlag(ItemHasContents, true);
}

MpvVideoItem::~MpvVideoItem() {
    qInfo() << "[cpap] ~MpvVideoItem";
    if (player_) {
        player_->setRenderContextReady(false);
    }
}

QQuickFramebufferObject::Renderer* MpvVideoItem::createRenderer() const {
    return new MpvRenderer(const_cast<MpvVideoItem*>(this));
}

void MpvVideoItem::setSource(QObject* source) {
    if (sourceObject_ == source) return;
    sourceObject_ = source;
    player_ = qobject_cast<MpvPlayer*>(source);
    // FBO 路径也必须在创建渲染上下文前初始化 mpv（render API 模式）。
    if (player_) player_->initializeRenderApi();
    emit sourceChanged();
    emit hasVideoChanged();
    update();
}

void MpvVideoItem::setHasVideo(bool value) {
    if (hasVideo_ == value) return;
    hasVideo_ = value;
    emit hasVideoChanged();
}

MpvRenderer::MpvRenderer(MpvVideoItem* item) : item_(item) {
    if (item_ && item_->player()) {
        mpv_ = item_->player()->handle();
    }
    ensureContext();
}

MpvRenderer::~MpvRenderer() {
    qInfo() << "[cpap] ~MpvRenderer begin";
    if (ctx_) {
        mpv_render_context_set_update_callback(ctx_, nullptr, nullptr);
        mpv_render_context_free(ctx_);
        ctx_ = nullptr;
    }
    qInfo() << "[cpap] ~MpvRenderer end";
}

void MpvRenderer::ensureContext() {
    if (ctx_ || !mpv_) return;

    mpv_opengl_init_params gl{glProcAddress, nullptr};
    mpv_render_param params[] = {
        {MPV_RENDER_PARAM_API_TYPE, const_cast<char*>(MPV_RENDER_API_TYPE_OPENGL)},
        {MPV_RENDER_PARAM_OPENGL_INIT_PARAMS, &gl},
        {MPV_RENDER_PARAM_INVALID, nullptr},
    };

    if (mpv_render_context_create(&ctx_, mpv_, params) < 0) {
        ctx_ = nullptr;
        return;
    }
    qInfo() << "[cpap] mpv render context created";

    if (item_ && item_->player()) {
        item_->player()->setRenderContextReady(true);
    }

    mpv_render_context_set_update_callback(ctx_, [](void* context) {
        auto* renderer = static_cast<MpvRenderer*>(context);
        MpvVideoItem* item = renderer->item();
        if (!item) return;
        QMetaObject::invokeMethod(item, [item] { item->update(); }, Qt::QueuedConnection);
    }, this);
}

void MpvRenderer::synchronize(QQuickFramebufferObject* item) {
    auto* videoItem = static_cast<MpvVideoItem*>(item);
    // FBO 是物理像素；mpv 的 viewport 必须与 FBO 尺寸一致，否则只画左上角一块。
    const qreal dpr = videoItem->window()
        ? videoItem->window()->effectiveDevicePixelRatio() : 1.0;
    size_ = QSize(qRound(videoItem->width() * dpr),
                  qRound(videoItem->height() * dpr));
    if (!mpv_ && videoItem->player()) {
        mpv_ = videoItem->player()->handle();
    }
}

void MpvRenderer::render() {
    if (!mpv_) return;
    ensureContext();
    if (!ctx_ || size_.isEmpty()) return;

    const int fboId = framebufferObject() ? static_cast<int>(framebufferObject()->handle()) : 0;
    mpv_opengl_fbo fbo{fboId, size_.width(), size_.height(), 0};
    int flipY = 1;
    mpv_render_param params[] = {
        {MPV_RENDER_PARAM_OPENGL_FBO, &fbo},
        {MPV_RENDER_PARAM_FLIP_Y, &flipY},
        {MPV_RENDER_PARAM_INVALID, nullptr},
    };
    mpv_render_context_render(ctx_, params);
}

} // namespace cpap
