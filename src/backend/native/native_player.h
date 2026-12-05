// SPDX-License-Identifier: LGPL-2.1-or-later
//
// NativePipeline 后端：FFmpeg 解码 + libplacebo/Vulkan 渲染，输出到 QML 场景纹理。
//
// 线程模型：
//   · UI 线程调用 open/seek/pause（只写原子标志）
//   · 工作线程做 解封装 → 解码 → 渲染 → 回读，并用 queued 调用把帧/状态投递回 UI
// 现阶段音频尚未接入，时钟退化为自适应（按 PTS 节流）。
#pragma once

#include <QImage>
#include <QTimer>
#include <QObject>
#include <QString>

#include <atomic>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "cpap/core/player_backend.h"
#include "cpap/pipeline/audio_sink.h"
#include "cpap/pipeline/gpu_context.h"
#include "cpap/pipeline/render_settings.h"
#include "cpap/pipeline/video_caps.h"
#include "cpap/pipeline/video_renderer.h"

namespace cpap::pipeline {
class FfmpegDemuxer;
class FfmpegDecoder;
class FfmpegAudioDecoder;
class VkContext;
class GpuVideoTexture;
class PlaceboRenderer;
} // namespace cpap::pipeline

namespace cpap::backend {

class NativePlayer : public QObject, public IPlayerBackend {
    Q_OBJECT

public:
    explicit NativePlayer(QObject* parent = nullptr);
    ~NativePlayer() override;

    void setStatusSink(IStatusSink* sink) override;

    bool open(std::string_view url, std::string* error) override;
    void close() override;

    void setPaused(bool paused) override;
    void stop() override;
    void seekTo(int64_t ms) override;
    void seekBy(int64_t deltaMs) override;
    void stepFrame(int direction) override;

    void setVolume(float volume) override;
    void setMuted(bool muted) override;
    void setSpeed(double speed) override;

    void selectAudioTrack(int id) override;
    void selectSubtitleTrack(int id) override;
    void setSubtitleVisible(bool visible) override;
    void setSubtitleFontSize(int points) override;
    void setVideoOption(std::string_view name, std::string_view value) override;

    FrameImage grabFrame() override;
    PlayerStatus status() const override;

    pipeline::VideoCaps videoCaps() const { return caps_; }

    /// 零拷贝模式：由外部提供 GPU 上下文与 D3D11 设备（与 Qt 场景图同一个），
    /// 渲染结果直接作为纹理交给 Qt，不做任何 CPU 回读。须在 open 前设置。
    void setGpuContext(pipeline::GpuContext* ctx, void* d3d11Device);

    /// 输出到 HDR 交换链（scRGB 线性 FP16）：由 main 依据显示器状态决定，须在 open 前设置。
    void setHdrOutput(bool enabled) { hdrOutput_ = enabled; }

signals:
    /// 工作线程 → UI 线程（自动 queued）。
    void frameReady(const QImage& frame);
    /// 零拷贝：直接给 Qt 一个 D3D11 纹理（quintptr 承载 ID3D11Texture2D*）。
    void frameTextureReady(quintptr texture, int width, int height, bool hdr);
    void statusChanged();

private:
    // 解码线程
    void decodeLoop();
    // GUI 线程（渲染与节拍）
    void renderTick();
    bool startRendering(std::string* err);
    void stopRendering();

    void pushStatus(const PlayerStatus& st);
    void stopThread();

    IStatusSink* sink_ = nullptr;

    mutable std::mutex statusMutex_;
    PlayerStatus status_;

    std::thread thread_;
    std::atomic<bool> running_{false};
    std::atomic<bool> paused_{false};
    std::atomic<bool> seekRequested_{false};
    std::atomic<int64_t> seekTargetMs_{0};
    std::atomic<int> stepRequest_{0};
    std::atomic<bool> stopRequested_{false};
    std::atomic<bool> eofReached_{false};

    // 单帧交接：解码线程投递，GUI 线程消费（避免两个线程同时用 GPU 设备）
    std::mutex frameMutexQueue_;
    std::condition_variable frameCv_;
    pipeline::DecodedFrame pendingFrame_;
    bool hasPending_ = false;
    pipeline::RenderTarget target_;
    QTimer* renderTimer_ = nullptr;
    int64_t lastStatusPush_ = 0;
    bool clockStarted_ = false;
    int64_t clockBase_ = 0;
    int64_t ptsBase_ = 0;

    // 解码线程独占
    std::unique_ptr<pipeline::FfmpegDemuxer> demuxer_;
    std::unique_ptr<pipeline::FfmpegDecoder> decoder_;
    std::unique_ptr<pipeline::FfmpegAudioDecoder> audioDecoder_;
    std::unique_ptr<pipeline::IAudioSink> audioSink_;
    std::atomic<long long> audioClockBaseSamples_{0};
    std::atomic<int64_t> audioClockBaseMs_{0};
    std::vector<float> audioScratch_;
    int audioOutChannels_ = 0;
    int audioOutRate_ = 48000;

    // GUI 线程独占（GPU 设备与渲染器）
    std::unique_ptr<pipeline::VkContext> vk_;
    pipeline::GpuContext* gpuContext_ = nullptr;  ///< 非空则走零拷贝（由 main 提供并持有）
    void* d3d11Device_ = nullptr;
    std::unique_ptr<pipeline::PlaceboRenderer> renderer_;
#if defined(Q_OS_WIN)
    std::unique_ptr<pipeline::GpuVideoTexture> gpuTexture_;
    pl_tex zeroCopyTarget_ = nullptr;
#endif
    pipeline::RenderSettings settings_;
    pipeline::VideoCaps caps_;
    bool hdrOutput_ = false;
    bool hdrPeakLogged_ = false;

    QImage lastFrame_;
    std::mutex frameMutex_;
    std::string url_;
};

} // namespace cpap::backend

Q_DECLARE_METATYPE(QImage)









