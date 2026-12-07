// SPDX-License-Identifier: LGPL-2.1-or-later
//
// QML 视频输出项（平台中立）。
//
// UI 只认识 `VideoOutputItem` 这一个类型名：给它播放器对象，它自己去找本平台的
// 实现（Windows 的 D3D11 零拷贝 / 其他平台的 CPU 回读）。这样 QML 里不会出现
// 任何平台专有类型名，也不需要写 `app.gpuZeroCopy` 之类的分支。
//
// 平台实现位于 `src/platform/<os>/`，通过继承追加各自的接线方式。
#pragma once

#include <QPointer>
#include <QQuickItem>

class QRectF;

namespace cpap {

class VideoOutputItem : public QQuickItem {
    Q_OBJECT
    Q_PROPERTY(qreal renderScale READ renderScale WRITE setRenderScale NOTIFY renderScaleChanged)
    Q_PROPERTY(bool zeroCopy READ zeroCopy WRITE setZeroCopy NOTIFY zeroCopyChanged)

public:
    explicit VideoOutputItem(QQuickItem* parent = nullptr);
    ~VideoOutputItem() override;

    /// 渲染分辨率倍数（超采样）：1 = 显示尺寸，2 = 2x（字幕与缩放更锐利）。
    qreal renderScale() const { return renderScale_; }
    void setRenderScale(qreal scale);

    /// 是否走 GPU 零拷贝（平台不支持时自动退化为回读）。
    bool zeroCopy() const { return zeroCopy_; }
    void setZeroCopy(bool on);

    /// 绑定播放器：内部按平台接好帧信号（零拷贝 / 回读各一套）。
    /// 可以重复调用（重新绑定会重建绘制项）。
    Q_INVOKABLE void attachPlayer(QObject* player);

public slots:
    /// 由平台实现的接线调用：把视频尺寸/HDR 报告给 UI。
    void reportVideoFormat(int width, int height, bool hdr);

signals:
    void renderScaleChanged();
    void zeroCopyChanged();
    /// 视频尺寸或 HDR 状态变化（UI 用来更新显示区域/提示）。
    void videoFormatChanged(int width, int height, bool hdr);

protected:
    /// 平台实现：创建真正绘制的子项并接好播放器信号（不含父子关系与几何）。
    virtual QQuickItem* createOutputItemImpl(bool zeroCopy) = 0;
    /// 平台实现：把超采样倍数应用到实际绘制项。
    virtual void applyRenderScale(QQuickItem* /*item*/, qreal /*scale*/) {}

    QObject* playerObject() const { return player_; }

    void geometryChange(const QRectF& newGeometry, const QRectF& oldGeometry) override;

private:
    void rebuildOutput();

    QObject* player_ = nullptr;
    QPointer<QQuickItem> output_;
    qreal renderScale_ = 1.0;
    bool zeroCopy_ = false;
};

/// 回读路径的绘制项（所有平台共用）：VideoTextureItem + frameReady 接线。
QQuickItem* createReadbackOutputItem(VideoOutputItem* host, QObject* player);

/// 只支持回读的平台（Android / Linux）用它注册 QML 类型 `VideoOutputItem`。
void registerReadbackVideoOutputItem();

} // namespace cpap
