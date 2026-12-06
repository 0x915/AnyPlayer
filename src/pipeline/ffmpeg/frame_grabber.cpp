// SPDX-License-Identifier: LGPL-2.1-or-later
#include "pipeline/ffmpeg/frame_grabber.h"

#include <QDebug>

#include <algorithm>
#include <cmath>
#include <cstring>

#include "pipeline/ffmpeg/ffmpeg_common.h"
#include "pipeline/ffmpeg/ffmpeg_demuxer.h"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libswscale/swscale.h>
}

namespace cpap::pipeline {

namespace {

// HDR → SDR：PQ 以 10000 nit 为 1.0，SDR 白点按 203 nit 处理（与播放路径一致）。
constexpr double kPqPeakNits = 10000.0;
constexpr double kSdrWhiteNits = 203.0;

double pqEotf(double v)
{
    // SMPTE ST 2084 反向 EOTF：信号 → 归一化亮度（1.0 == 10000 nit）
    const double m1 = 2610.0 / 16384.0;
    const double m2 = 2523.0 / 4096.0 * 128.0;
    const double c1 = 3424.0 / 4096.0;
    const double c2 = 2413.0 / 4096.0 * 32.0;
    const double c3 = 2392.0 / 4096.0 * 32.0;
    const double p = std::pow(std::clamp(v, 0.0, 1.0), 1.0 / m2);
    const double num = std::max(p - c1, 0.0);
    const double den = c2 - c3 * p;
    if (den <= 0.0)
        return 0.0;
    return std::pow(num / den, 1.0 / m1);
}

double hlgEotf(double v)
{
    // BT.2100 HLG 反 OETF（场景线性）；系统增益并入归一化。
    const double a = 0.17883277;
    const double b = 0.28466892;
    const double c = 0.55991073;
    const double x = std::clamp(v, 0.0, 1.0);
    if (x <= 0.5)
        return (x * x) / 3.0;
    return (std::exp((x - c) / a) + b) / 12.0;
}

double srgbEncode(double linear)
{
    const double x = std::clamp(linear, 0.0, 1.0);
    return x <= 0.0031308 ? x * 12.92 : 1.055 * std::pow(x, 1.0 / 2.4) - 0.055;
}

inline uint8_t toByte(double linear)
{
    return uint8_t(std::lround(std::clamp(srgbEncode(linear), 0.0, 1.0) * 255.0));
}

/// BT.2020 → BT.709（线性域）。
inline void bt2020ToBt709(double& r, double& g, double& b)
{
    const double rr = 1.6605 * r - 0.5876 * g - 0.0728 * b;
    const double gg = -0.1246 * r + 1.1329 * g - 0.0083 * b;
    const double bb = -0.0182 * r - 0.1006 * g + 1.1187 * b;
    r = rr;
    g = gg;
    b = bb;
}

} // namespace

FrameGrabber::FrameGrabber() = default;

FrameGrabber::~FrameGrabber()
{
    close();
}

bool FrameGrabber::open(const std::string& url, int targetHeight, std::string* err)
{
    close();
    targetHeight_ = std::clamp(targetHeight, 32, 1080);

    demuxer_ = std::make_unique<FfmpegDemuxer>();
    std::string demuxErr;
    if (!demuxer_->open(url, &demuxErr)) {
        if (err)
            *err = demuxErr;
        close();
        return false;
    }

    const auto* info = demuxer_->info().videoStream();
    stream_ = demuxer_->videoStream();
    if (!info || !stream_) {
        if (err)
            *err = "没有视频流";
        close();
        return false;
    }

    streamIndex_ = info->index;
    // selectStreams() 收的是「视频轨在 info.video 里的下标」，不是 AVStream index。
    videoSlot_ = 0;
    const auto& videos = demuxer_->info().video;
    for (size_t i = 0; i < videos.size(); i++) {
        if (videos[i].index == streamIndex_) {
            videoSlot_ = int(i);
            break;
        }
    }
    durationMs_ = demuxer_->info().durationMs;
    frameRate_ = info->frameRate;
    // PQ(16) / HLG(18) 需要色调映射，否则预览会发灰发白。
    transfer_ = info->color.transfer;
    primaries_ = info->color.primaries;
    hdrSource_ = transfer_ == 16 || transfer_ == 18;

    demuxer_->selectStreams(videoSlot_, -1, -1);

    if (!openDecoder(err)) {
        close();
        return false;
    }
    return true;
}

bool FrameGrabber::openDecoder(std::string* err)
{
    if (!stream_)
        return false;
    const AVCodec* codec = avcodec_find_decoder(stream_->codecpar->codec_id);
    if (!codec) {
        if (err)
            *err = std::string("找不到解码器：") + avcodec_get_name(stream_->codecpar->codec_id);
        return false;
    }

    codec_ = avcodec_alloc_context3(codec);
    if (!codec_) {
        if (err)
            *err = "内存不足（AVCodecContext）";
        return false;
    }
    int rc = avcodec_parameters_to_context(codec_, stream_->codecpar);
    if (rc < 0) {
        if (err)
            *err = "参数拷贝失败：" + ffmpeg::avErrorString(rc);
        return false;
    }
    codec_->pkt_timebase = stream_->time_base;
    // 帧级多线程：4K 上单线程解一整个 GOP 要好几秒。上限 4 线程——足够把取帧压进
    // 时间预算内，又不至于为一帧缩略图占掉几百 MB 的帧缓冲（4K 一帧就是 25MB）。
    codec_->thread_count = 4;
    codec_->thread_type = FF_THREAD_FRAME;

    rc = avcodec_open2(codec_, codec, nullptr);
    if (rc < 0) {
        if (err)
            *err = "打开解码器失败：" + ffmpeg::avErrorString(rc);
        return false;
    }

    frame_ = av_frame_alloc();
    if (!frame_) {
        if (err)
            *err = "内存不足（AVFrame）";
        return false;
    }
    return true;
}

void FrameGrabber::closeDecoder()
{
    if (sws_) {
        sws_freeContext(sws_);
        sws_ = nullptr;
    }
    if (frame_)
        av_frame_free(&frame_);
    if (codec_)
        avcodec_free_context(&codec_);
}

void FrameGrabber::close()
{
    closeDecoder();
    if (demuxer_) {
        demuxer_->close();
        demuxer_.reset();
    }
    stream_ = nullptr;
    streamIndex_ = -1;
    durationMs_ = 0;
    frameRate_ = 0.0;
    hdrSource_ = false;
}

int64_t FrameGrabber::durationMs() const
{
    return durationMs_;
}

double FrameGrabber::frameRate() const
{
    return frameRate_;
}

void FrameGrabber::flushDecoder()
{
    if (codec_)
        avcodec_flush_buffers(codec_);
}

bool FrameGrabber::grab(int64_t positionMs, bool exact, GrabbedImage* out, std::string* err)
{
    if (!out)
        return false;
    out->clear();
    if (!demuxer_ || !codec_)
        return false;

    const auto t0 = std::chrono::steady_clock::now();
    if (!decodeAt(std::max<int64_t>(0, positionMs), exact, err))
        return false;
    const bool ok = convertToBgra(frame_, out, err);
    if (qEnvironmentVariableIsSet("CPAP_PREVIEW_DEBUG")) {
        const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                            std::chrono::steady_clock::now() - t0)
                            .count();
        qInfo("[cpap] 预览取帧 %lldms 用时 %lldms (%dx%d)%s", (long long)positionMs,
              (long long)ms, out->width, out->height, ok ? "" : " 失败");
    }
    return ok;
}

bool FrameGrabber::decodeAt(int64_t positionMs, bool exact, std::string* err)
{
    // 拖动进度条时目标位置是连续往前走的：只要还在同一段范围内就继续往前解，
    // 不重新 seek —— 4K 上每次 seek 都要从关键帧重解一遍，代价极高。
    const bool continueForward = lastPtsMs_ >= 0 && positionMs >= lastPtsMs_
                                 && positionMs - lastPtsMs_ <= 3000;
    if (!continueForward) {
        const int64_t seekTo = std::max<int64_t>(0, positionMs);
        if (!demuxer_->seek(seekTo)) {
            if (err)
                *err = demuxer_->lastError();
            return false;
        }
        flushDecoder();
        av_frame_unref(frame_);
        lastPtsMs_ = -1;
    }
    // 不要求精确命中时，跳过非参考帧：解码量能少一大半，画面差异肉眼几乎看不出来。
    if (codec_)
        codec_->skip_frame = exact ? AVDISCARD_DEFAULT : AVDISCARD_NONREF;

    bool got = false;
    int64_t lastPts = lastPtsMs_ >= 0 ? lastPtsMs_ : 0;
    // 时间预算：4K HEVC 10bit 从关键帧解到目标可能要 1s 以上。超过预算就先给
    // 已经解出来的帧（差几帧，426px 的缩略图肉眼看不出来），保证悬停不卡。
    const auto budgetStart = std::chrono::steady_clock::now();
    for (int guard = 0; guard < 8000; guard++) {
        Packet packet;
        if (!demuxer_->readPacket(&packet)) {
            if (demuxer_->eof())
                break;
            continue;
        }

        if (packet.streamIndex == streamIndex_) {
            const auto* pkt = static_cast<const AVPacket*>(packet.data.get());
            if (pkt) {
                const int rc = avcodec_send_packet(codec_, pkt);
                if (rc < 0 && rc != AVERROR(EAGAIN) && rc != AVERROR_EOF) {
                    if (err)
                        *err = "送包失败：" + ffmpeg::avErrorString(rc);
                    packet.data.reset();
                    return false;
                }
            }
        }
        packet.data.reset();

        for (;;) {
            const int rc = avcodec_receive_frame(codec_, frame_);
            if (rc == AVERROR(EAGAIN) || rc == AVERROR_EOF)
                break;
            if (rc < 0) {
                if (err)
                    *err = "取帧失败：" + ffmpeg::avErrorString(rc);
                return false;
            }

            got = true;
            if (frame_->pts != AV_NOPTS_VALUE)
                lastPts = av_rescale_q(frame_->pts, stream_->time_base, AVRational{1, 1000});
            lastPtsMs_ = lastPts;

            // 不要求精确时，第一个解出来的帧就够（跳转点附近）；否则要等到目标时刻之后。
            if (!exact || lastPts >= positionMs)
                return true;
            const auto spent = std::chrono::duration_cast<std::chrono::milliseconds>(
                                   std::chrono::steady_clock::now() - budgetStart)
                                   .count();
            if (spent > 350)
                return true;   // 超出预算：先给手上这一帧
            av_frame_unref(frame_);
        }
    }

    // 到文件末尾：手里可能还留着最后一帧，能用就用。
    if (got)
        return true;
    if (err)
        *err = "没有解出任何帧";
    return false;
}

bool FrameGrabber::convertToBgra(const AVFrame* frame, GrabbedImage* out, std::string* err)
{
    if (!frame || !out || frame->width <= 0 || frame->height <= 0)
        return false;

    const int srcW = frame->width;
    const int srcH = frame->height;
    int dstH = std::min(srcH, targetHeight_);
    int dstW = std::max(2, int(std::lround(double(srcW) * dstH / srcH)));
    dstW &= ~1;

    const AVPixelFormat srcFmt = AVPixelFormat(frame->format);
    const AVPixelFormat dstFmt = hdrSource_ ? AV_PIX_FMT_RGB48LE : AV_PIX_FMT_BGRA;

    sws_ = sws_getCachedContext(sws_, srcW, srcH, srcFmt, dstW, dstH, dstFmt, SWS_BILINEAR,
                                nullptr, nullptr, nullptr);
    if (!sws_) {
        if (err)
            *err = "无法创建缩放上下文";
        return false;
    }
    const int srcRange = frame->color_range == AVCOL_RANGE_JPEG ? 1 : 0;
    const int colorspace = frame->colorspace != AVCOL_SPC_UNSPECIFIED
                               ? frame->colorspace
                               : stream_->codecpar->color_space;
    // sws_setColorspaceDetails 会直接 memcpy 两张表，传 nullptr 会立刻 AV。
    const int* srcTable = sws_getCoefficients(colorspace);
    const int* dstTable = sws_getCoefficients(SWS_CS_DEFAULT);
    sws_setColorspaceDetails(sws_, srcTable, srcRange, dstTable, 1, 0, 1 << 16, 1 << 16);

    out->width = dstW;
    out->height = dstH;
    out->stride = dstW * 4;
    out->bgra.assign(size_t(out->stride) * size_t(dstH), 0);

    if (!hdrSource_) {
        uint8_t* dstData[4] = {out->bgra.data(), nullptr, nullptr, nullptr};
        int dstLines[4] = {out->stride, 0, 0, 0};
        if (sws_scale(sws_, frame->data, frame->linesize, 0, srcH, dstData, dstLines) <= 0) {
            if (err)
                *err = "缩放失败";
            out->clear();
            return false;
        }
        return true;
    }

    // HDR：先转成 16 位 RGB（仍是 PQ/HLG 编码、BT.2020 原色），再逐像素处理。
    std::vector<uint8_t> rgb48(size_t(dstW) * size_t(dstH) * 6, 0);
    uint8_t* hdrData[4] = {rgb48.data(), nullptr, nullptr, nullptr};
    int hdrLines[4] = {dstW * 6, 0, 0, 0};
    if (sws_scale(sws_, frame->data, frame->linesize, 0, srcH, hdrData, hdrLines) <= 0) {
        if (err)
            *err = "HDR 缩放失败";
        out->clear();
        return false;
    }
    return tonemapHdr(rgb48.data(), dstW, dstH, dstW * 6, out);
}

bool FrameGrabber::tonemapHdr(const uint8_t* rgb48, int width, int height, int srcStride,
                              GrabbedImage* out) const
{
    const bool hlg = transfer_ == 18;
    const bool bt2020 = primaries_ != 1 && primaries_ != 2;   // 非 BT.709/sRGB 就按 BT.2020

    for (int y = 0; y < height; y++) {
        const uint16_t* row = reinterpret_cast<const uint16_t*>(rgb48 + size_t(y) * srcStride);
        uint8_t* dst = out->bgra.data() + size_t(y) * size_t(out->stride);
        for (int x = 0; x < width; x++) {
            const auto decode = [hlg](uint16_t sample) {
                const double v = double(sample) / 65535.0;
                return hlg ? hlgEotf(v) * 12.0    // HLG：场景线性 → 相对 1000nit 峰值
                           : pqEotf(v) * kPqPeakNits / kSdrWhiteNits;
            };
            double r = decode(row[x * 3 + 0]);
            double g = decode(row[x * 3 + 1]);
            double b = decode(row[x * 3 + 2]);
            if (bt2020)
                bt2020ToBt709(r, g, b);

            // 扩展 Reinhard（白点 4×SDR 白）：高光有层次，暗部不被压死。
            constexpr double white = 4.0;
            r = r * (1.0 + r / (white * white)) / (1.0 + r);
            g = g * (1.0 + g / (white * white)) / (1.0 + g);
            b = b * (1.0 + b / (white * white)) / (1.0 + b);

            dst[x * 4 + 0] = toByte(b);
            dst[x * 4 + 1] = toByte(g);
            dst[x * 4 + 2] = toByte(r);
            dst[x * 4 + 3] = 255;
        }
    }
    return true;
}

} // namespace cpap::pipeline
