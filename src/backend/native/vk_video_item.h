// SPDX-License-Identifier: LGPL-2.1-or-later
//
// 场景纹理路线（doc/17 §6.3 路线 A）：把我们的 VkImage 变成 QML 场景图里的一个纹理节点。
//
// 与 libplacebo 共用同一个 VkDevice，所以这里是**零拷贝**：
//   libplacebo 渲染到 VkImage → QRhiTexture 包装 → QSGTexture 采样
// 浮层（进度条/控制栏/OSD）就是普通 QML 项，天然叠在它上面。
#pragma once

#include <QQuickItem>
#include <QSize>

class QSGTexture;
class QRhiTexture;

namespace cpap::backend {

class VkVideoItem : public QQuickItem {
    Q_OBJECT

public:
    explicit VkVideoItem(QQuickItem* parent = nullptr);
    ~VkVideoItem() override;

    /// 指定要显示的图像（quint64 是为了不把 Vulkan 类型带进 Qt 头文件）。
    void setVideoImage(quint64 vkImage, const QSize& size);
    QSize videoSize() const { return imageSize_; }

protected:
    QSGNode* updatePaintNode(QSGNode* oldNode, UpdatePaintNodeData* data) override;

private:
    void releaseTextures();

    quint64 image_ = 0;
    QSize imageSize_;
    QRhiTexture* rhiTexture_ = nullptr;
    QSGTexture* sgTexture_ = nullptr;
};

} // namespace cpap::backend
