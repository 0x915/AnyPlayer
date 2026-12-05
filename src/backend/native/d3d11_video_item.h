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

    /// 渲染分辨率倍数（超采样）：1 = 显示尺寸，2 = 2x（字幕与缩放更锐利）。
    Q_PROPERTY(qreal renderScale READ renderScale WRITE setRenderScale NOTIFY renderScaleChanged)

public:
    explicit D3d11VideoItem(QQuickItem* parent = nullptr);
    ~D3d11VideoItem() override;

    qreal renderScale() const { return renderScale_; }
    void setRenderScale(qreal scale);

signals:
    void renderScaleChanged();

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
    /// 纹理即将被替换/销毁：播放器必须先丢掉对它的包装。
    void textureDetached();

protected:
    QSGNode* updatePaintNode(QSGNode* oldNode, UpdatePaintNodeData* data) override;

private:
    /// 纹理不能在 updatePaintNode 里立刻 delete：当前帧的命令还可能引用它。
    /// 这里先放进「退役槽」，下一帧开头再真正释放。
    void retireTexture();
    void collectRetired();

    QSize size_;          ///< 视频像素尺寸（决定 HDR 格式与宽高比）
    QSize renderSize_;    ///< 呈现纹理的物理像素尺寸（= 视频尺寸 × 超采样倍数）
    qreal renderScale_ = 1.0;
    bool hdr_ = false;
    bool hdrDirty_ = false;
    bool formatKnown_ = false;
    bool dirty_ = false;
    QObject* player_ = nullptr;
    /// 非持有：QRhiTexture 的所有权在创建后即转给 sgTexture_（createTextureFromRhiTexture），
    /// 这里只留指针用于 create()/nativeTexture()。**绝不能自己 delete 它**（会双重释放）。
    QRhiTexture* rhiTexture_ = nullptr;
    QSGTexture* sgTexture_ = nullptr;
    QSGTexture* retiredSg_ = nullptr;
};

} // namespace cpap::backend
