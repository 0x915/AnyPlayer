// SPDX-License-Identifier: LGPL-2.1-or-later
#include "backend/native/video_texture_item.h"

#include <QQuickWindow>
#include <QSGSimpleTextureNode>
#include <QSGTexture>

namespace cpap::backend {

VideoTextureItem::VideoTextureItem(QQuickItem* parent) : QQuickItem(parent)
{
    setFlag(QQuickItem::ItemHasContents, true);
}

VideoTextureItem::~VideoTextureItem() = default;

void VideoTextureItem::setFrame(const QImage& frame)
{
    if (frame.isNull())
        return;
    frame_ = frame;
    dirty_ = true;
    update();
}

QSGNode* VideoTextureItem::updatePaintNode(QSGNode* oldNode, UpdatePaintNodeData*)
{
    const bool haveNewFrame = dirty_ && !frame_.isNull() && window();
    // 没有帧也没有旧节点时不要建节点：场景图会把「无纹理的纹理节点」当成错误。
    if (!oldNode && !haveNewFrame && !texture_)
        return nullptr;

    auto* node = static_cast<QSGSimpleTextureNode*>(oldNode);
    if (!node) {
        node = new QSGSimpleTextureNode();
        // 纹理由我们自己管理：换帧时延迟释放上一帧，避免渲染批次仍引用它。
        node->setOwnsTexture(false);
        node->setFiltering(QSGTexture::Linear);
        if (texture_)
            node->setTexture(texture_);
    }

    if (haveNewFrame) {
        if (QSGTexture* tex = window()->createTextureFromImage(frame_)) {
            node->setTexture(tex);
            if (texture_)
                texture_->deleteLater();
            texture_ = tex;
        }
        dirty_ = false;
    }

    const QSizeF size = boundingRect().size();
    if (node->texture() && !frame_.isNull() && size.height() > 0) {
        // 保持宽高比并居中（MPC-HC 的「适应窗口」默认行为）。
        const qreal srcAspect = qreal(frame_.width()) / qreal(frame_.height());
        const qreal dstAspect = size.width() / size.height();
        QRectF rect(0, 0, size.width(), size.height());
        if (srcAspect > dstAspect) {
            const qreal h = size.width() / srcAspect;
            rect = QRectF(0, (size.height() - h) / 2.0, size.width(), h);
        } else {
            const qreal w = size.height() * srcAspect;
            rect = QRectF((size.width() - w) / 2.0, 0, w, size.height());
        }
        node->setRect(rect);
    } else {
        node->setRect(QRectF(0, 0, size.width(), size.height()));
    }

    return node;
}

} // namespace cpap::backend
