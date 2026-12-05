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

D3d11VideoItem::~D3d11VideoItem() = default;

void D3d11VideoItem::setVideoFormat(int width, int height, bool hdr)
{
    if (width <= 0 || height <= 0)
        return;
    if (formatKnown_ && size_ == QSize(width, height) && hdr_ == hdr)
        return;
    size_ = QSize(width, height);
    hdr_ = hdr;
    formatKnown_ = true;
    releaseTexture();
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

void D3d11VideoItem::releaseTexture()
{
    if (sgTexture_) {
        delete sgTexture_;
        sgTexture_ = nullptr;
    }
    if (rhiTexture_) {
        delete rhiTexture_;
        rhiTexture_ = nullptr;
    }
}

QSGNode* D3d11VideoItem::updatePaintNode(QSGNode* oldNode, UpdatePaintNodeData*)
{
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

    if (canRender && !rhiTexture_) {
        QRhi* rhi = window()->rhi();
        rhiTexture_ = rhi->newTexture(hdr_ ? QRhiTexture::RGBA16F : QRhiTexture::RGBA8, size_, 1,
                                      QRhiTexture::RenderTarget);
        const bool created = rhiTexture_->create();
        if (created) {
            QRhiTexture::NativeTexture native = rhiTexture_->nativeTexture();
            if (native.object) {
                sgTexture_ = window()->createTextureFromRhiTexture(rhiTexture_);
                if (sgTexture_) {
                    sgTexture_->setFiltering(QSGTexture::Linear);
                    node->setTexture(sgTexture_);
                }
                // 把 Qt 自己创建的纹理交给播放器，由 libplacebo 直接渲染进去。
                emit textureAttached(quintptr(native.object), size_.width(), size_.height(), hdr_);
            }
        } else {
            qWarning("[cpap] 无法创建 QRhiTexture（零拷贝）");
            delete rhiTexture_;
            rhiTexture_ = nullptr;
        }
    }
    if (dirty_)
        dirty_ = false;

    const QSizeF itemSize = boundingRect().size();
    if (node->texture() && size_.height() > 0 && itemSize.height() > 0) {
        const qreal srcAspect = qreal(size_.width()) / qreal(size_.height());
        const qreal dstAspect = itemSize.width() / itemSize.height();
        QRectF rect(0, 0, itemSize.width(), itemSize.height());
        if (srcAspect > dstAspect) {
            const qreal h = itemSize.width() / srcAspect;
            rect = QRectF(0, (itemSize.height() - h) / 2.0, itemSize.width(), h);
        } else {
            const qreal w = itemSize.height() * srcAspect;
            rect = QRectF((itemSize.width() - w) / 2.0, 0, w, itemSize.height());
        }
        node->setRect(rect);
    } else {
        node->setRect(QRectF(0, 0, itemSize.width(), itemSize.height()));
    }
    return node;
}

} // namespace cpap::backend





