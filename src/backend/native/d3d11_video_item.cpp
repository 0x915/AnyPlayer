// SPDX-License-Identifier: LGPL-2.1-or-later
#include "backend/native/d3d11_video_item.h"

#include <QDebug>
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
    releaseTextures();
}

void D3d11VideoItem::setVideoTexture(quintptr texture, int width, int height, bool hdr)
{
    if (texture == 0 || width <= 0 || height <= 0)
        return;
    if (texture_ != texture || size_ != QSize(width, height) || hdr_ != hdr) {
        // 尺寸/格式变了才重建 QRhi 包装；内容更新是同一张纹理，无需重建。
        releaseTextures();
        texture_ = texture;
        size_ = QSize(width, height);
        hdr_ = hdr;
    }
    dirty_ = true;
    update();
}

void D3d11VideoItem::releaseTextures()
{
    if (sgTexture_) {
        delete sgTexture_;
        sgTexture_ = nullptr;
    }
    if (rhiTexture_) {
        delete rhiTexture_;
        rhiTexture_ = nullptr;
    }
    texture_ = 0;
}

QSGNode* D3d11VideoItem::updatePaintNode(QSGNode* oldNode, UpdatePaintNodeData*)
{
    const bool haveFrame = texture_ != 0 && window() && window()->rhi();
    if (!oldNode && !haveFrame && !sgTexture_)
        return nullptr;

    auto* node = static_cast<QSGSimpleTextureNode*>(oldNode);
    if (!node) {
        node = new QSGSimpleTextureNode();
        node->setOwnsTexture(false);
        node->setFiltering(QSGTexture::Linear);
    }

    if (haveFrame && !sgTexture_) {
        QRhi* rhi = window()->rhi();
        rhiTexture_ = rhi->newTexture(hdr_ ? QRhiTexture::RGBA16F : QRhiTexture::RGBA8, size_, 1);
        QRhiTexture::NativeTexture native;
        native.object = quint64(texture_);
        native.layout = 0;  // D3D11 不使用 layout
        const bool created = rhiTexture_->createFrom(native);
        if (created) {
            sgTexture_ = window()->createTextureFromRhiTexture(rhiTexture_);
            if (sgTexture_) {
                sgTexture_->setFiltering(QSGTexture::Linear);
                node->setTexture(sgTexture_);
            }
        } else {
            qWarning("[cpap] D3D11 纹理包装失败（QRhiTexture::createFrom）");
            delete rhiTexture_;
            rhiTexture_ = nullptr;
        }
    }
    if (dirty_ && sgTexture_)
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





