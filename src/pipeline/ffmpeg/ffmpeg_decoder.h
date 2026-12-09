// SPDX-License-Identifier: LGPL-2.1-or-later
//
// FFmpeg 解码实现（IDecoder）。
//
// 一份代码覆盖三平台：硬件解码的差异只体现在「探测哪个 AVHWDeviceType」，
// 由 src/pipeline/platform/<os>/hw_preference_*.cpp 提供常量。
//
// S1 阶段：硬件帧经 av_hwframe_transfer_data 取回 CPU 再交给渲染器
//（零拷贝的 VkImage 垫片属于 S2/S4/S5，届时替换 convertFrame 内部实现即可）。
#pragma once

#include <memory>
#include <string>
#include <deque>

#include "cpap/pipeline/decoder.h"

struct AVCodec;
struct AVCodecContext;
struct AVFrame;
struct AVStream;
struct AVBufferRef;
struct SwsContext;

namespace cpap::pipeline {

class FfmpegDemuxer;

class FfmpegDecoder final : public IDecoder {
public:
    FfmpegDecoder();
    ~FfmpegDecoder() override;

    FfmpegDecoder(const FfmpegDecoder&) = delete;
    FfmpegDecoder& operator=(const FfmpegDecoder&) = delete;

    /// 打开 url（内部自建 demuxer，选默认视频流）。
    bool open(const std::string& url, const DecoderConfig& cfg, std::string* err) override;

    /// 复用已有 demuxer 打开当前选中的视频流。
    bool openStream(FfmpegDemuxer& demuxer, const DecoderConfig& cfg, std::string* err);

    DecoderKind kind() const override { return kind_; }
    bool sendPacket(const void* packet) override;
    bool receiveFrame(DecodedFrame* out) override;
    void flush() override;

    /// open(url) 时创建；openStream 时为 nullptr。
    FfmpegDemuxer* demuxer() const { return demuxer_.get(); }

    /// "vulkan" / "d3d11va" / "software"，写进 VideoCaps::detail。
    const std::string& hwTag() const { return hwTag_; }
    const std::string& lastError() const { return err_; }

private:
    bool openCodec(AVStream* stream, const DecoderConfig& cfg, std::string* err);
    bool tryOpen(AVStream* stream, const AVCodec* codec, int hwType,
                 const DecoderConfig& cfg, std::string* err);
    bool plugHwDevice(AVStream* stream, const AVCodec* codec, int hwType,
                      const DecoderConfig& cfg, std::string* detail);
    bool toCpuFrame(AVFrame* src, AVFrame** out, std::string* err);
    /// 把一帧（可能是暂存的）转成输出结构。
    bool decodeToOutput(AVFrame* src, DecodedFrame* out);
    void closeCodec();

    std::unique_ptr<FfmpegDemuxer> demuxer_;
    AVCodecContext* ctx_ = nullptr;
    AVBufferRef* hwDevice_ = nullptr;
    AVFrame* decoded_ = nullptr;
    AVFrame* transferred_ = nullptr;
    SwsContext* sws_ = nullptr;
    /// 输入队列满（EAGAIN）时先排空的已解码帧：绝不能丢包，否则会缺参考帧。
    std::deque<AVFrame*> pending_;
    bool passthroughHw_ = false;   ///< 硬件帧直通（不拷回 CPU）
    /// 码流级色彩信息（硬解帧常常不在 AVFrame 上重复 VUI，需要它兜底）
    ColorInfo streamColor_;
    int streamIndex_ = -1;  ///< 只解码这个流；其他流的包直接忽略
    int hwPixFmt_ = -1;     ///< 硬件像素格式（AV_PIX_FMT_D3D11 等）
    int tbNum_ = 1;   ///< 码流时间基（避免在头文件里出现 FFmpeg 的 AVRational）
    int tbDen_ = 1000;
    DecoderKind kind_ = DecoderKind::None;
    std::string hwTag_ = "software";
    std::string err_;
};

} // namespace cpap::pipeline


