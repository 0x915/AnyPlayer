// SPDX-License-Identifier: LGPL-2.1-or-later
#include "backend/native/d3d11_video_item.h"

#include <QMetaObject>
#include <QQuickWindow>
#include <QSGSimpleTextureNode>
#include <QSGTexture>

#include <QtGui/private/qrhi_p.h>

namespace cpap::backend {

D3d11VideoItem::D3d11VideoItem(QQuickItem* parent) : QQuickItem(parent)
{
    setFlag(QQuickItem::ItemHasContents, true);
}

D3d11VideoItem::~D3d11VideoItem()
{
    // 项被销毁（例如窗口重建）时，播放器可能还包装着这张纹理：
    // 必须先让它放手，否则下一帧会写进已释放的 D3D11 纹理。
    if (player_) {
        QMetaObject::invokeMethod(player_, "detachPresentTarget", Qt::DirectConnection);
    }
    collectRetired();
}

void D3d11VideoItem::setRenderScale(qreal scale)
{
    const qreal clamped = qBound(1.0, scale, 3.0);
    if (qFuzzyCompare(clamped, renderScale_))
        return;
    renderScale_ = clamped;
    update();
    emit renderScaleChanged();
}

void D3d11VideoItem::setVideoFormat(int width, int height, bool hdr)
{
    if (width <= 0 || height <= 0)
        return;
    if (formatKnown_ && size_ == QSize(width, height) && hdr_ == hdr)
        return;
    if (hdr_ != hdr)
        hdrDirty_ = true;
    size_ = QSize(width, height);
    hdr_ = hdr;
    formatKnown_ = true;
    // 纹理在渲染线程里按需重建（这里不能碰 RHI 资源）。
    update();
}

void D3d11VideoItem::setPlayer(QObject* player)
{
    player_ = player;
}

void D3d11VideoItem::markFrameReady()
{
    dirty_ = true;
    update();
}

void D3d11VideoItem::retireTexture()
{
    if (!rhiTexture_)
        return;
    // 必须先让播放器丢掉包装：它会在 GPU 干完后销毁 pl_tex。
    // 注意用直连调用——信号在渲染线程发出，队列化会晚到，播放器就会写进已释放的纹理。
    if (player_)
        QMetaObject::invokeMethod(player_, "detachPresentTarget", Qt::DirectConnection);
    // 上一张退役纹理已经完整过了一帧，这时才可以真正释放。
    collectRetired();
    retiredSg_ = sgTexture_;
    retiredRhi_ = rhiTexture_;
    sgTexture_ = nullptr;
    rhiTexture_ = nullptr;
    renderSize_ = QSize();
}

void D3d11VideoItem::collectRetired()
{
    // QRhiTexture 可能在上一帧的命令里被引用：必须等这一帧才开始删。
    if (retiredSg_) {
        delete retiredSg_;
        retiredSg_ = nullptr;
    }
    if (retiredRhi_) {
        delete retiredRhi_;
        retiredRhi_ = nullptr;
    }
}

QSGNode* D3d11VideoItem::updatePaintNode(QSGNode* oldNode, UpdatePaintNodeData*)
{
    collectRetired();

    const bool canRender = formatKnown_ && window() && window()->rhi();
    if (!oldNode && !canRender && !sgTexture_)
        return nullptr;

    auto* node = static_cast<QSGSimpleTextureNode*>(oldNode);
    if (!node) {
        node = new QSGSimpleTextureNode();
        node->setOwnsTexture(false);
        node->setFiltering(QSGTexture::Linear);
    }

    // 渲染线程内直接驱动播放器渲染一帧（同一线程才能安全共用 D3D11 设备）。
    if (player_ && rhiTexture_) {
        QMetaObject::invokeMethod(player_, "renderFrameNow", Qt::DirectConnection);
    }

    // 渲染分辨率 = 视频分辨率 × 超采样倍数（与窗口大小无关：窗口缩放不再重建纹理，
    // 这条路径在 D3D11 上重建 Qt 纹理很容易崩）。1x 时就是原分辨率，Qt 只做贴图。
    const qreal scale = renderScale_ > 1.0 ? renderScale_ : qreal(1.0);
    const QSize want(qMax(1, qRound(size_.width() * scale)),
                     qMax(1, qRound(size_.height() * scale)));

    if (canRender && (!rhiTexture_ || hdrDirty_ || renderSize_ != want)) {
        retireTexture();
        hdrDirty_ = false;
        QRhi* rhi = window()->rhi();
        rhiTexture_ = rhi->newTexture(hdr_ ? QRhiTexture::RGBA16F : QRhiTexture::RGBA8, want, 1,
                                      QRhiTexture::RenderTarget);
        if (rhiTexture_->create()) {
            renderSize_ = want;
            const QRhiTexture::NativeTexture native = rhiTexture_->nativeTexture();
            if (native.object) {
                sgTexture_ = window()->createTextureFromRhiTexture(rhiTexture_);
                if (sgTexture_) {
                    sgTexture_->setFiltering(QSGTexture::Linear);
                    node->setTexture(sgTexture_);
                }
                // 把 Qt 自己创建的纹理交给播放器，由 libplacebo 直接渲染进去。
                // 同样用直连：必须在下一帧渲染前完成包装。
                if (player_) {
                    QMetaObject::invokeMethod(
                        player_, "attachPresentTarget", Qt::DirectConnection,
                        Q_ARG(quintptr, quintptr(native.object)), Q_ARG(int, want.width()),
                        Q_ARG(int, want.height()), Q_ARG(bool, hdr_));
                } else {
                    emit textureAttached(quintptr(native.object), want.width(), want.height(),
                                         hdr_);
                }
            }
        } else {
            qWarning("[cpap] 无法创建 QRhiTexture（零拷贝）");
            delete rhiTexture_;
            rhiTexture_ = nullptr;
        }
    }
    if (dirty_)
        dirty_ = false;

    if (node->texture()) {
        const QSizeF itemSize = boundingRect().size();
        node->setRect(QRectF(0, 0, itemSize.width(), itemSize.height()));
    }
    return node;
}

} // namespace cpap::backend


