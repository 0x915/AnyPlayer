// SPDX-License-Identifier: LGPL-2.1-or-later
//
// 零拷贝视频层（Windows / D3D11）。
//
// 方向：**Qt 创建 QRhiTexture**（Qt 自己拥有 SRV 与采样路径），
// 我们把它的原生 ID3D11Texture2D 交给 libplacebo 直接渲染进去。
// 这样既没有 GPU→CPU 回读，也不用 QRhiTexture::createFrom（实测那条路会崩）。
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
    /// 播放器告知视频尺寸与是否 HDR（用于创建匹配的 QRhiTexture）。
    void setVideoFormat(int width, int height, bool hdr);
    /// 播放器渲染完一帧（内容在同一张纹理里），请求重绘。
    void markFrameReady();
    /// 交给本项一个播放器对象：渲染会在渲染线程内直接调用它。
    void setPlayer(QObject* player);

signals:
    /// 纹理就绪/变化后把原生句柄交给播放器（quintptr 承载 ID3D11Texture2D*）。
    void textureAttached(quintptr texture, int width, int height, bool hdr);

protected:
    QSGNode* updatePaintNode(QSGNode* oldNode, UpdatePaintNodeData* data) override;

private:
    void releaseTexture();

    QSize size_;
    bool hdr_ = false;
    bool formatKnown_ = false;
    bool dirty_ = false;
    QObject* player_ = nullptr;
    QRhiTexture* rhiTexture_ = nullptr;
    QSGTexture* sgTexture_ = nullptr;
};

} // namespace cpap::backend

