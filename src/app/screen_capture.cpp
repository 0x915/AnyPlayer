// SPDX-License-Identifier: LGPL-2.1-or-later
#include "app/screen_capture.h"
#include "platform/platform.h"

#include <QEventLoop>
#include <QFile>
#include <QObject>
#include <QQuickWindow>
#include <QSGRendererInterface>
#include <QTimer>
#include <QVector>

#include <QtGui/private/qrhi_p.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <memory>

namespace cpap {
namespace {

constexpr float kScRgbWhiteNits = 80.0f;   // scRGB: 1.0 = 80 cd/m^2

float halfToFloat(quint16 h)
{
    const quint32 sign = (h >> 15) & 0x1u;
    const quint32 exp = (h >> 10) & 0x1fu;
    const quint32 mant = h & 0x3ffu;
    float value = 0.0f;
    if (exp == 0) {
        value = std::ldexp(float(mant), -24);
    } else if (exp == 31) {
        value = mant ? std::nanf("") : INFINITY;
    } else {
        value = std::ldexp(float(mant | 0x400u), int(exp) - 25);
    }
    return sign ? -value : value;
}

inline float srgbEncode(float v)
{
    v = std::clamp(v, 0.0f, 1.0f);
    return v <= 0.0031308f ? 12.92f * v : 1.055f * std::pow(v, 1.0f / 2.4f) - 0.055f;
}

QString readbackFormatName(QRhiTexture::Format format)
{
    switch (format) {
    case QRhiTexture::RGBA8: return QStringLiteral("RGBA8");
    case QRhiTexture::BGRA8: return QStringLiteral("BGRA8");
    case QRhiTexture::RGBA16F: return QStringLiteral("RGBA16F");
    case QRhiTexture::RGB10A2: return QStringLiteral("RGB10A2");
    default: return QStringLiteral("format(%1)").arg(int(format));
    }
}

struct GrabState
{
    QRhiReadbackResult result;
    QRhiSwapChainHdrInfo hdrInfo {};
    bool haveHdrInfo = false;
    bool done = false;
    QString error;
};

[[nodiscard]] QImage imageFromReadback(const QByteArray& bytes, const QSize& size,
                                       QRhiTexture::Format format, bool yUp)
{
    if (size.isEmpty())
        return {};

    QImage::Format imageFormat = QImage::Format_Invalid;
    int bytesPerPixel = 4;
    switch (format) {
    case QRhiTexture::BGRA8:
        imageFormat = QImage::Format_ARGB32_Premultiplied;   // little-endian BGRA
        break;
    case QRhiTexture::RGBA8:
        imageFormat = QImage::Format_RGBA8888_Premultiplied;
        break;
    default:
        return {};
    }
    bytesPerPixel = 4;

    const int stride = size.width() * bytesPerPixel;
    QImage image(size, imageFormat);
    if (image.isNull())
        return {};
    const uchar* src = reinterpret_cast<const uchar*>(bytes.constData());
    for (int y = 0; y < size.height(); ++y) {
        const int srcRow = yUp ? size.height() - 1 - y : y;
        std::memcpy(image.scanLine(y), src + qsizetype(srcRow) * stride, size_t(stride));
    }
    return image;
}

} // namespace

void WindowCapture::sample(const QPoint& p, float out[4]) const
{
    out[0] = out[1] = out[2] = out[3] = 0.0f;
    if (!image.rect().contains(p))
        return;
    if (hasLinear()) {
        const qsizetype i = (qsizetype(p.y()) * pixelSize.width() + p.x()) * 4;
        for (int c = 0; c < 4; ++c)
            out[c] = linear.at(int(i) + c);
        return;
    }
    const QColor color = image.pixelColor(p);
    out[0] = float(color.redF());
    out[1] = float(color.greenF());
    out[2] = float(color.blueF());
    out[3] = float(color.alphaF());
}

void WindowCapture::sampleDisplay(const QPoint& p, int out[4]) const
{
    out[0] = out[1] = out[2] = out[3] = 0;
    if (!image.rect().contains(p))
        return;
    if (hasLinear()) {
        float lin[4];
        sample(p, lin);
        const float a = std::clamp(lin[3], 0.0f, 1.0f);
        const float scale = a > 1e-4f ? 1.0f / a : 0.0f;
        for (int c = 0; c < 3; ++c) {
            const float nits = std::max(0.0f, lin[c] * scale) * kScRgbWhiteNits;
            const float encoded = srgbEncode(nits / float(sdrWhiteNits));
            out[c] = int(std::lround(std::clamp(encoded * a, 0.0f, 1.0f) * 255.0f));
        }
        out[3] = int(std::lround(a * 255.0f));
        return;
    }
    const QColor color = image.pixelColor(p);
    out[0] = color.red();
    out[1] = color.green();
    out[2] = color.blue();
    out[3] = color.alpha();
}

WindowCapture grabWindowHdrAware(QQuickWindow* window, int timeoutMs)
{
    WindowCapture cap;
    if (!window) {
        cap.error = QStringLiteral("窗口为空");
        return cap;
    }
    QRhi* rhi = static_cast<QRhi*>(
        window->rendererInterface()->getResource(window, QSGRendererInterface::RhiResource));
    if (!rhi) {
        cap.error = QStringLiteral("场景图尚未初始化（无 QRhi）");
        return cap;
    }

    auto state = std::make_shared<GrabState>();

    // afterRendering 在场景图主渲染 pass 已经 endPass() 之后发出（帧还没
    // endFrame），此时可以合法地提交回读用的 resource update。
    // afterRenderPassRecording 在 pass 内部，不能塞资源更新。
    //
    // 线程渲染循环里 GUI 线程必须继续跑事件循环（渲染线程同步时要和 GUI
    // 线程握手），所以这里用嵌套事件循环等待，不能用阻塞式信号量。
    QEventLoop loop;
    QTimer deadline;
    deadline.setSingleShot(true);
    bool timedOut = false;
    QObject::connect(&deadline, &QTimer::timeout, &loop, [&timedOut, &loop]() {
        timedOut = true;
        loop.quit();
    });

    const QMetaObject::Connection connection = QObject::connect(
        window, &QQuickWindow::afterRendering, window,
        [window, state, &loop]() {
            auto* sc = static_cast<QRhiSwapChain*>(window->rendererInterface()->getResource(
                window, QSGRendererInterface::RhiSwapchainResource));
            auto* rhi = static_cast<QRhi*>(window->rendererInterface()->getResource(
                window, QSGRendererInterface::RhiResource));
            if (!sc || !rhi) {
                state->error = QStringLiteral("交换链不可用");
                QMetaObject::invokeMethod(&loop, "quit", Qt::QueuedConnection);
                return;
            }
            QRhiCommandBuffer* cb = sc->currentFrameCommandBuffer();
            if (!cb) {
                state->error = QStringLiteral("交换链命令缓冲不可用");
                QMetaObject::invokeMethod(&loop, "quit", Qt::QueuedConnection);
                return;
            }
            state->hdrInfo = sc->hdrInfo();
            state->haveHdrInfo = true;
            QRhiResourceUpdateBatch* updates = rhi->nextResourceUpdateBatch();
            QRhiReadbackDescription rb;   // 空 = 当前交换链后背缓冲
            updates->readBackTexture(rb, &state->result);
            cb->resourceUpdate(updates);
            rhi->finish();
            state->done = true;
            QMetaObject::invokeMethod(&loop, "quit", Qt::QueuedConnection);
        },
        Qt::DirectConnection);

    deadline.start(timeoutMs);
    window->update();
    loop.exec();
    QObject::disconnect(connection);
    if (timedOut && !state->done) {
        cap.error = QStringLiteral("等待渲染帧超时（窗口不可见？）");
        return cap;
    }
    if (!state->done) {
        cap.error = state->error.isEmpty() ? QStringLiteral("截帧被取消") : state->error;
        return cap;
    }

    const QRhiReadbackResult& result = state->result;
    cap.pixelSize = result.pixelSize;
    cap.hdr = result.format == QRhiTexture::RGBA16F;
    cap.formatName = readbackFormatName(result.format);
    // 优先用平台（DXGI）的真实值：Qt 的 hdrInfo 在 Vulkan 后端只是默认值
    // （SDR 白点 200 / 峰值 1000），拿来映射截图会把颜色算偏。
    cap.sdrWhiteNits = cpap::platform().displaySdrWhiteNits();
    cap.maxNits = cpap::platform().displayPeakNits();
    if (cap.sdrWhiteNits <= 1.0) {
        cap.sdrWhiteNits = 203.0;
        if (state->haveHdrInfo && state->hdrInfo.limitsType == QRhiSwapChainHdrInfo::LuminanceInNits
            && state->hdrInfo.sdrWhiteLevel > 1.0f) {
            cap.sdrWhiteNits = double(state->hdrInfo.sdrWhiteLevel);
            cap.maxNits = double(state->hdrInfo.limits.luminanceInNits.maxLuminance);
        }
    }

    const bool yUp = rhi->isYUpInFramebuffer();
    const QSize size = result.pixelSize;
    if (size.isEmpty() || result.data.isEmpty()) {
        cap.error = QStringLiteral("回读结果为空");
        return cap;
    }

    if (!cap.hdr) {
        cap.image = imageFromReadback(result.data, size, result.format, yUp);
        cap.ok = !cap.image.isNull();
        if (!cap.ok)
            cap.error = QStringLiteral("未知的 SDR 回读格式 %1").arg(cap.formatName);
        return cap;
    }

    // scRGB 线性 FP16：先展开成 float（RGBA，premultiplied），再映射成可看的 SDR PNG。
    const int w = size.width();
    const int h = size.height();
    const auto* src = reinterpret_cast<const quint16*>(result.data.constData());
    if (result.data.size() < qsizetype(w) * h * 8) {
        cap.error = QStringLiteral("FP16 回读数据长度不足");
        return cap;
    }

    cap.linear.resize(w * h * 4);
    cap.image = QImage(size, QImage::Format_RGBA8888_Premultiplied);
    if (cap.image.isNull()) {
        cap.error = QStringLiteral("无法分配截图缓冲");
        return cap;
    }

    for (int y = 0; y < h; ++y) {
        const int srcRow = yUp ? h - 1 - y : y;
        const quint16* srcLine = src + qsizetype(srcRow) * w * 4;
        float* linLine = cap.linear.data() + qsizetype(y) * w * 4;
        uchar* dstLine = cap.image.scanLine(y);
        for (int x = 0; x < w; ++x) {
            float c[4];
            for (int k = 0; k < 4; ++k)
                c[k] = halfToFloat(srcLine[x * 4 + k]);
            std::memcpy(linLine + x * 4, c, sizeof(c));

            const float a = std::clamp(c[3], 0.0f, 1.0f);
            const float scale = a > 1e-4f ? 1.0f / a : 0.0f;
            for (int k = 0; k < 3; ++k) {
                const float nits = std::max(0.0f, c[k] * scale) * kScRgbWhiteNits;
                const float encoded = srgbEncode(nits / float(cap.sdrWhiteNits));
                dstLine[x * 4 + k] = uchar(std::lround(std::clamp(encoded * a, 0.0f, 1.0f) * 255.0f));
            }
            dstLine[x * 4 + 3] = uchar(std::lround(a * 255.0f));
        }
    }
    cap.ok = true;
    return cap;
}

QString describeCapture(const WindowCapture& cap)
{
    if (!cap.ok)
        return QStringLiteral("截图失败：%1").arg(cap.error);

    QStringList lines;
    lines << QStringLiteral("格式=%1 尺寸=%2x%3 HDR(scRGB)=%4 SDR白点=%5nits 峰值=%6nits")
                 .arg(cap.formatName)
                 .arg(cap.pixelSize.width())
                 .arg(cap.pixelSize.height())
                 .arg(cap.hdr ? QStringLiteral("是") : QStringLiteral("否"))
                 .arg(cap.sdrWhiteNits, 0, 'f', 1)
                 .arg(cap.maxNits, 0, 'f', 1);

    const int w = cap.pixelSize.width();
    const int h = cap.pixelSize.height();
    const QPoint points[] = {
        QPoint(std::min(8, w - 1), std::min(8, h - 1)),
        QPoint(w / 2, std::min(8, h - 1)),
        QPoint(w / 2, h / 2),
        QPoint(std::min(8, w - 1), h / 2),
        QPoint(w / 2, std::max(0, h - 6)),
        QPoint(std::max(0, w - 8), h / 2),
    };
    const char* labels[] = {"左上", "上中", "中心", "左中", "下中", "右中"};
    for (int i = 0; i < 6; ++i) {
        const QPoint p = points[i];
        float lin[4] = {0, 0, 0, 0};
        int disp[4] = {0, 0, 0, 0};
        cap.sample(p, lin);
        cap.sampleDisplay(p, disp);
        if (cap.hasLinear()) {
            lines << QStringLiteral("  %1(%2,%3) 线性=(%4, %5, %6, a=%7) → 显示=(%8,%9,%10)")
                         .arg(QString::fromUtf8(labels[i]))
                         .arg(p.x()).arg(p.y())
                         .arg(lin[0], 0, 'f', 4).arg(lin[1], 0, 'f', 4)
                         .arg(lin[2], 0, 'f', 4).arg(lin[3], 0, 'f', 3)
                         .arg(disp[0]).arg(disp[1]).arg(disp[2]);
        } else {
            lines << QStringLiteral("  %1(%2,%3) sRGB=(%4,%5,%6) a=%7")
                         .arg(QString::fromUtf8(labels[i]))
                         .arg(p.x()).arg(p.y())
                         .arg(disp[0]).arg(disp[1]).arg(disp[2]).arg(disp[3]);
        }
    }
    return lines.join(QLatin1Char('\n'));
}

bool writeLinearPfm(const WindowCapture& cap, const QString& path)
{
    if (!cap.hasLinear())
        return false;
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return false;
    const int w = cap.pixelSize.width();
    const int h = cap.pixelSize.height();
    // PFM 是 1.0 字节序（大端）标记：正数表示大端，负数表示小端。
    // 像素从最后一行开始写（PFM 是自下而上）。
    file.write("-1.0\n");
    file.write(QByteArray::number(w) + ' ' + QByteArray::number(h) + '\n');
    file.write("PF\n");
    QByteArray row;
    row.resize(w * 3 * int(sizeof(float)));
    for (int y = h - 1; y >= 0; --y) {
        auto* dst = reinterpret_cast<float*>(row.data());
        const float* src = cap.linear.constData() + qsizetype(y) * w * 4;
        for (int x = 0; x < w; ++x) {
            dst[x * 3 + 0] = src[x * 4 + 0];
            dst[x * 3 + 1] = src[x * 4 + 1];
            dst[x * 3 + 2] = src[x * 4 + 2];
        }
        file.write(row);
    }
    return true;
}

} // namespace cpap
