// SPDX-License-Identifier: LGPL-2.1-or-later
//
// HDR 感知的窗口截图。
//
// QQuickWindow::grabWindow() 在 SDR 交换链上没问题，但 scRGB(HDR) 交换链的
// 后背缓冲是 R16G16B16A16_FLOAT，Qt 6.8 的 QSGRhiSupport::grabAndBlockInCurrentFrame()
// 仍按 RGBA8888 解释回读数据 —— 每个像素的 8 字节被当成 2 个 8 位 RGBA 像素，
// 拍出来的 PNG 是垃圾。这里自己在渲染线程里回读交换链后背缓冲：
//   · RGBA16F（scRGB）→ 线性光，按 SDR 白点做 sRGB 编码，得到与显示器观感一致的 PNG；
//   · BGRA8/RGBA8（SDR）→ 直接按 sRGB 保存。
// 仅用于诊断（--grab / 远程截图），不参与播放路径。
#pragma once

#include <QImage>
#include <QPoint>
#include <QString>
#include <QVector>

class QQuickWindow;

namespace cpap {

struct WindowCapture
{
    bool ok = false;
    bool hdr = false;          ///< 交换链是否为 scRGB(HDR)
    QSize pixelSize;           ///< 交换链像素尺寸
    QString formatName;        ///< 回读格式（诊断日志）
    double sdrWhiteNits = 203.0;
    double maxNits = 0.0;      ///< 交换链报的最大亮度（0 = 未知）
    QImage image;              ///< 可直接保存的 SDR 视图（BGRA/RGBA8，premultiplied）
    QVector<float> linear;     ///< HDR 时的线性 scRGB（RGBA 4 float/像素，premultiplied）
    QString error;

    bool hasLinear() const { return hdr && linear.size() == pixelSize.width() * pixelSize.height() * 4; }
    /// 取像素：HDR 返回线性 scRGB（含 alpha），SDR 返回 sRGB 编码值（0~1）。
    void sample(const QPoint& p, float out[4]) const;
    /// 把同一像素换算成显示值（0~255，HDR 按 sdrWhiteNits 映射）。
    void sampleDisplay(const QPoint& p, int out[4]) const;
};

/// 在 GUI 线程调用：等下一帧渲染完，回读窗口交换链后背缓冲。
WindowCapture grabWindowHdrAware(QQuickWindow* window, int timeoutMs = 5000);

/// 诊断文本：格式、尺寸、若干采样点（线性值 + 显示值）。
QString describeCapture(const WindowCapture& cap);

/// 把 HDR 截图的线性 scRGB 数据写成 PFM（float RGB，自上而下），
/// 便于用外部工具逐像素核对亮度；非 HDR 截图返回 false。
bool writeLinearPfm(const WindowCapture& cap, const QString& path);

} // namespace cpap
