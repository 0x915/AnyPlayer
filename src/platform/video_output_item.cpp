// SPDX-License-Identifier: LGPL-2.1-or-later
#include "video_output_item.h"

namespace cpap {

VideoOutputItem::VideoOutputItem(QQuickItem* parent) : QQuickItem(parent) {
    setFlag(ItemHasContents, false);
}

VideoOutputItem::~VideoOutputItem() = default;

void VideoOutputItem::setRenderScale(qreal scale) {
    const qreal clamped = qBound(0.25, scale, 4.0);
    if (qFuzzyCompare(renderScale_, clamped))
        return;
    renderScale_ = clamped;
    if (output_)
        applyRenderScale(output_.data(), renderScale_);
    emit renderScaleChanged();
}

void VideoOutputItem::setZeroCopy(bool on) {
    if (zeroCopy_ == on)
        return;
    zeroCopy_ = on;
    // 零拷贝与回读是两种绘制项：切换时重建。
    rebuildOutput();
    emit zeroCopyChanged();
}

void VideoOutputItem::attachPlayer(QObject* player) {
    if (player_ == player)
        return;
    player_ = player;
    rebuildOutput();
}

void VideoOutputItem::reportVideoFormat(int width, int height, bool hdr) {
    emit videoFormatChanged(width, height, hdr);
}

void VideoOutputItem::geometryChange(const QRectF& newGeometry, const QRectF& oldGeometry) {
    QQuickItem::geometryChange(newGeometry, oldGeometry);
    if (output_)
        output_->setSize(QSizeF(newGeometry.width(), newGeometry.height()));
}

void VideoOutputItem::rebuildOutput() {
    if (output_) {
        // 先断开所有连接再销毁，避免旧项继续收到播放器的帧信号。
        QObject* old = output_.data();
        QObject::disconnect(static_cast<QObject*>(old), nullptr, this, nullptr);
        if (player_)
            QObject::disconnect(player_, nullptr, static_cast<QObject*>(old), nullptr);
        delete old;
        output_ = nullptr;
    }
    if (!player_)
        return;

    QQuickItem* item = createOutputItemImpl(zeroCopy_);
    if (!item)
        return;

    item->setParentItem(this);
    item->setSize(size());
    applyRenderScale(item, renderScale_);
    output_ = item;
}

} // namespace cpap
