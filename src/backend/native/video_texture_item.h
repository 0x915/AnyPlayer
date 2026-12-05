// SPDX-License-Identifier: LGPL-2.1-or-later
//
// 视频呈现项：把一帧图像当作 QML 场景图里的纹理节点。
//
// 当前实现：接收 QImage（渲染器回读后的结果）→ QSGTexture。
//   优点：不依赖 Qt 私有头，也不存在「两个渲染器争一张图的布局」这类问题；
//   代价：每帧一次 GPU→CPU 回读。
// 后续优化：换成 VkImage + QRhiTexture::createFrom 的零拷贝路径，
//   只需替换 updatePaintNode 内部，QML 与 PlayerService 都不用改。
#pragma once

#include <QImage>
#include <QQuickItem>

class QSGTexture;

namespace cpap::backend {

class VideoTextureItem : public QQuickItem {
    Q_OBJECT

public:
    explicit VideoTextureItem(QQuickItem* parent = nullptr);
    ~VideoTextureItem() override;

public slots:
    /// 由 GUI 线程调用（渲染线程通过 queued signal 投递）。
    void setFrame(const QImage& frame);

protected:
    QSGNode* updatePaintNode(QSGNode* oldNode, UpdatePaintNodeData* data) override;

private:
    QImage frame_;
    QSGTexture* texture_ = nullptr;
    bool dirty_ = false;
};

} // namespace cpap::backend
