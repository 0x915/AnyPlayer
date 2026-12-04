// SPDX-License-Identifier: LGPL-2.1-or-later
#include "backend/native/vk_video_item.h"

#include <QQuickWindow>
#include <QSGSimpleTextureNode>
#include <QSGTexture>

#include <QtGui/private/qrhi_p.h>

#include <cstdio>

namespace cpap::backend {

VkVideoItem::VkVideoItem(QQuickItem* parent) : QQuickItem(parent)
{
    setFlag(QQuickItem::ItemHasContents, true);
}

VkVideoItem::~VkVideoItem()
{
    releaseTextures();
}

void VkVideoItem::setVideoImage(quint64 vkImage, const QSize& size)
{
    if (image_ == vkImage && imageSize_ == size)
        return;
    if (image_ != vkImage)
        releaseTextures();
    image_ = vkImage;
    imageSize_ = size;
    update();
}

void VkVideoItem::releaseTextures()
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

QSGNode* VkVideoItem::updatePaintNode(QSGNode* oldNode, UpdatePaintNodeData*)
{
    auto* node = static_cast<QSGSimpleTextureNode*>(oldNode);
    if (!node) {
        node = new QSGSimpleTextureNode();
        node->setOwnsTexture(false);
    }

    if (!sgTexture_ && image_ != 0 && window() && window()->rhi()) {
        QRhi* rhi = window()->rhi();
        rhiTexture_ = rhi->newTexture(QRhiTexture::RGBA8, imageSize_, 1);
        QRhiTexture::NativeTexture native;
        native.object = image_;
        native.layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        const bool ok = rhiTexture_->createFrom(native);
        if (ok) {
            sgTexture_ = window()->createTextureFromRhiTexture(rhiTexture_);
            if (sgTexture_) {
                sgTexture_->setFiltering(QSGTexture::Linear);
                // libplacebo 的输出首行在图像顶部，与 QML 坐标系一致。
                node->setTexture(sgTexture_);
            }
        } else {
            delete rhiTexture_;
            rhiTexture_ = nullptr;
        }
    }

    node->setRect(boundingRect());
    return node;
}

} // namespace cpap::backend


