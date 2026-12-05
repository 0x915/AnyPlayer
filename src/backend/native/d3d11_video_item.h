// SPDX-License-Identifier: LGPL-2.1-or-later
//
// 零拷贝视频层（Windows / D3D11）：直接采样 libplacebo 渲染好的 D3D11 纹理。
//
// 数据全程留在这块显存里：libplacebo（同设备的独立上下文）写入 → Qt 场景图采样。
// 没有 vkCmdCopyImageToBuffer，也没有 QImage 上传。
#pragma once

#include <QQuickItem>
#include <QSize>

class QSGTexture;
class QRhiTexture;

namespace cpap::backend {

class D3d11VideoItem : public QQuickItem {
    Q_OBJECT

public:
    explicit D3d11VideoItem(QQuickItem* parent = nullptr);
    ~D3d11VideoItem() override;

public slots:
    /// texture 是 ID3D11Texture2D*（quintptr 承载，避免把 D3D 类型带进 Qt 头文件）。
    void setVideoTexture(quintptr texture, int width, int height, bool hdr);

protected:
    QSGNode* updatePaintNode(QSGNode* oldNode, UpdatePaintNodeData* data) override;

private:
    void releaseTextures();

    quintptr texture_ = 0;
    QSize size_;
    bool hdr_ = false;
    bool dirty_ = false;
    QRhiTexture* rhiTexture_ = nullptr;
    QSGTexture* sgTexture_ = nullptr;
};

} // namespace cpap::backend
