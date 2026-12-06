// SPDX-License-Identifier: LGPL-2.1-or-later
//
// 缩略图抓帧器：独立的「第二路解码」，只解出单帧并缩到目标高度。
//
// 与主播放路径完全无关（自己的 demuxer/解码器/线程），因此悬停预览不会影响正在播放的
// 实例。固定软件解码：缩略图只需要一帧，硬件解码的设备建立开销反而更大。
//
// 颜色：HDR（PQ / HLG）源在这里就做色调映射 + BT.2020→BT.709 + sRGB 编码，
// 输出 8 位 BGRA。这样预览气泡在 SDR/HDR 显示器上都是正常亮度与色彩
// （UI 层本来就是 SDR 内容，由 Qt 负责合成到 HDR 交换链）。
#pragma once

#include <algorithm>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

struct AVCodecContext;
struct AVFrame;
struct AVStream;
struct AVPacket;
struct SwsContext;

namespace cpap::pipeline {

class FfmpegDemuxer;

/// 抓帧结果：8 位 BGRA，stride 已按行对齐。
struct GrabbedImage {
    int width = 0;
    int height = 0;
    int stride = 0;
    std::vector<uint8_t> bgra;

    bool valid() const { return width > 0 && height > 0 && !bgra.empty(); }
    void clear()
    {
        width = height = stride = 0;
        bgra.clear();
    }
};

class FrameGrabber {
public:
    FrameGrabber();
    ~FrameGrabber();

    FrameGrabber(const FrameGrabber&) = delete;
    FrameGrabber& operator=(const FrameGrabber&) = delete;

    /// 打开媒体并定位视频流；targetHeight 决定输出高度（宽度按源宽高比）。
    bool open(const std::string& url, int targetHeight, std::string* err);
    void close();
    bool isOpen() const { return demuxer_ != nullptr; }

    int64_t durationMs() const;
    double frameRate() const;
    bool hdrSource() const { return hdrSource_; }

    /// 抓取 positionMs 附近的一帧。
    /// exact=false 时允许返回跳转到的关键帧（更快）；exact=true 会解码到目标时刻。
    bool grab(int64_t positionMs, bool exact, GrabbedImage* out, std::string* err);

    /// 输出高度（像素）：预览气泡的实际像素高度，保证 1:1 不发虚。
    void setTargetHeight(int height)
    {
        targetHeight_ = std::clamp(height, 32, 1080);
    }

private:
    bool openDecoder(std::string* err);
    void closeDecoder();
    void flushDecoder();

    bool decodeAt(int64_t positionMs, bool exact, std::string* err);
    bool convertToBgra(const AVFrame* frame, GrabbedImage* out, std::string* err);
    bool tonemapHdr(const uint8_t* rgb48, int width, int height, int srcStride,
                    GrabbedImage* out) const;

    std::unique_ptr<FfmpegDemuxer> demuxer_;
    AVStream* stream_ = nullptr;
    AVCodecContext* codec_ = nullptr;
    AVFrame* frame_ = nullptr;
    SwsContext* sws_ = nullptr;

    int streamIndex_ = -1;   ///< AVStream index
    int videoSlot_ = 0;      ///< 在 MediaInfo::video 里的下标（selectStreams 用它）
    int targetHeight_ = 160;
    bool hdrSource_ = false;
    int64_t durationMs_ = 0;
    int64_t lastPtsMs_ = -1;   ///< 上次解出的帧时间（用于「继续往前解」的优化）
    double frameRate_ = 0.0;
    int transfer_ = 2;   ///< AVColorTransferCharacteristic
    int primaries_ = 2;  ///< AVColorPrimaries
};

} // namespace cpap::pipeline
