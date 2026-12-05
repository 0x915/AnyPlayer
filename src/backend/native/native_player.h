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

class QQuickWindow;
#include <QObject>
#include <QString>

#include <atomic>
#include <condition_variable>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "cpap/core/player_backend.h"
#include "cpap/pipeline/audio_sink.h"
#include "cpap/pipeline/gpu_context.h"
#include "cpap/pipeline/render_settings.h"
#include "cpap/pipeline/subtitle.h"
#include "cpap/pipeline/video_caps.h"
#include "cpap/pipeline/video_renderer.h"


namespace cpap::pipeline {
class D3D11Context;
class FfmpegDemuxer;
class FfmpegDecoder;
class FfmpegAudioDecoder;
class FfmpegSubtitleDecoder;
class AssEngine;
class VkContext;
class GpuVideoTexture;
class D3D11FramePlanes;
class PlaceboRenderer;
} // namespace cpap::pipeline

namespace cpap::backend {

class NativePlayer : public QObject, public IPlayerBackend {
    Q_OBJECT

public:
    explicit NativePlayer(QObject* parent = nullptr);
    ~NativePlayer() override;

    void setStatusSink(IStatusSink* sink) override;

    /// 显示区域（物理像素）：渲染目标跟它走，视频缩放与字幕都在这个分辨率上完成。
    void setSurfaceSize(int width, int height) override;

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
    void setSubtitleOption(std::string_view name, std::string_view value) override;
    void setVideoOption(std::string_view name, std::string_view value) override;

    FrameImage grabFrame() override;
    PlayerStatus status() const override;

    pipeline::VideoCaps videoCaps() const { return caps_; }

    /// 渲染分辨率倍数（1.0 = 显示尺寸；2.0 = 2x 超采样，字幕与缩放都更锐利）。
    void setRenderScale(double scale) { renderScale_ = scale; }
    Q_INVOKABLE double renderScale() const { return renderScale_; }

    /// 字幕单独超采样倍数：只放大 libass 画布，视频渲染分辨率不变（默认 2.0）。
    void setSubtitleRenderScale(double scale);

    /// 零拷贝模式：渲染结果直接作为纹理交给 Qt（需 setRenderWindow 提供窗口）。
    void enableZeroCopy(bool enabled) { zeroCopy_ = enabled; }
    /// 渲染窗口：用它的 D3D11 设备创建我们的 GPU 上下文与纹理（同一设备才能被采样）。
    void setRenderWindow(QQuickWindow* window) { renderWindow_ = window; }

    /// 兼容旧接口：外部提供 GPU 上下文（非零拷贝时用于 Vulkan 渲染）。
    void setGpuContext(pipeline::GpuContext* ctx, void* d3d11Device);

    /// 输出到 HDR 交换链（scRGB 线性 FP16）：由 main 依据显示器状态决定，须在 open 前设置。
    void setHdrOutput(bool enabled) { hdrOutput_ = enabled; }

public slots:
    /// 场景图侧把 Qt 自己创建的 QRhiTexture 的原生句柄交给我们渲染（避免 createFrom）。
    void attachPresentTarget(quintptr d3d11Texture, int width, int height, bool hdr);
    /// 场景图即将销毁/替换那张纹理：先丢掉我们的 pl_tex 包装，避免悬空引用。
    void detachPresentTarget();
    /// 当前是否还握着（会话内的）呈现目标：重新打开文件会整体重建 GPU 上下文，
    /// 场景图据此判断需不需要重新 attach。
    Q_INVOKABLE bool presentTargetAttached() const;
    /// 由场景图在渲染线程内调用：把当前该显示的一帧渲染进呈现目标。
    void renderFrameNow();
signals:
    /// 工作线程 → UI 线程（自动 queued）。
    void frameReady(const QImage& frame);
    /// 零拷贝：直接给 Qt 一个 D3D11 纹理（quintptr 承载 ID3D11Texture2D*）。
    void frameTextureReady(quintptr texture, int width, int height, bool hdr);
    /// 零拷贝：这一帧已渲染到 Qt 的纹理，请重绘一次。
    void framePresented();
    /// 零拷贝：请求场景图重绘一次（会触发绘制内的渲染）。
    void requestRepaint();
    /// 视频格式已知（场景图据此创建匹配的 QRhiTexture）。
    void videoFormatKnown(int width, int height, bool hdr);
    /// 零拷贝不可用（需渲染线程内渲染）：UI 应切回回读路径。
    void zeroCopyUnavailable();
    void statusChanged();

public:
    /// 供 QML 在创建视频层时主动查询（信号可能在项创建前就发过了）。
    Q_INVOKABLE int videoWidth() const { return videoWidth_; }
    Q_INVOKABLE int videoHeight() const { return videoHeight_; }
    Q_INVOKABLE bool videoHdr() const { return hdrOutput_; }

private:
    // ---- 字幕：解码线程 → 渲染线程的命令队列（libass 只在一个线程里用）----
    struct SubCommand {
        enum class Kind { Font, Header, Script, Event, Flush } kind = Kind::Event;
        std::string text;                    ///< Font 名 / Header / Script
        std::vector<uint8_t> bytes;          ///< Font 数据
        pipeline::SubtitleEvent event;       ///< Event
    };

    void enqueueSubtitle(SubCommand cmd);
    /// 渲染线程：把队列里的命令灌进 libass。
    void drainSubtitleQueue();
    /// 渲染线程：准备这一帧的字幕叠加层。
    void appendSubtitleOverlay(int64_t ptsMs, std::vector<pipeline::OverlayLayer>* out);
    /// 解码线程：按当前请求打开/关闭字幕轨。
    void syncSubtitleTrack();
    /// 解码线程：把（重新生成的）脚本文本投递给渲染线程。
    void pushSubtitleTrackLoaded();
    pipeline::SubtitleStyle subtitleStyle() const;

    // 解码线程
    void decodeLoop();
    // GUI 线程（渲染与节拍）
    void renderTick();
    void renderPendingFrame();
    bool ensureRenderer(std::string* err);
    bool startRendering(std::string* err);
    void stopRendering();

    void pushStatus(const PlayerStatus& st);
    void stopThread();

    // ---- 音频喂送：解码线程只入队，独立线程阻塞写入 sink ----
    // sink 的 write() 在环形缓冲满时会阻塞（约一个缓冲周期 ≈80ms）。
    // 如果在解码线程里直接写，视频解码会被音频喂送拖住 —— 表现为画面周期性卡住/掉帧。
    void startAudioFeeder();
    void stopAudioFeeder();
    void pushAudio(const float* data, int samples);
    void clearAudioQueue();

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
    /// 跳转/打开后：下一帧要用它自己的 PTS 重新建立音画时钟基准
    /// （否则会拿旧基准去比较新位置的帧，画面会一直「还没到时间」而冻住）。
    std::atomic<bool> clockRebase_{true};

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

    // 音频喂送队列（解码线程 → 音频线程）
    std::thread audioFeeder_;
    std::mutex audioMutex_;
    std::condition_variable audioCv_;
    std::deque<std::vector<float>> audioQueue_;
    size_t audioQueuedBytes_ = 0;
    size_t audioQueueMaxBytes_ = 0;   ///< 上限 ≈2 秒，超出丢最旧（防止落后累积）
    std::atomic<bool> audioFeederRunning_{false};

    // 字幕：解码线程独占解码器，渲染线程独占 libass
    std::unique_ptr<pipeline::FfmpegSubtitleDecoder> subDecoder_;
    std::vector<int> subTrackIds_;         ///< 可切换的字幕轨（AVStream index）
    bool subTrackListReady_ = false;
    std::atomic<int> subtitleWanted_{-1};  ///< 请求的字幕轨（AVStream index，-1 关）
    std::atomic<bool> subtitleVisible_{true};
    std::atomic<bool> subtitleStyleDirty_{false};
    std::atomic<bool> subtitleTrackResync_{false};
    mutable std::mutex subStyleMutex_;
    pipeline::SubtitleStyle subStyle_;
    std::mutex subMutex_;
    std::deque<SubCommand> subQueue_;
    int subRequestedTrack_ = -1;           ///< 解码线程看到的最后一次请求

    // 渲染线程独占（libass 与字幕位图）
    std::unique_ptr<pipeline::AssEngine> ass_;
    bool assFailed_ = false;
    int subOverlayW_ = 0;      ///< libass 画布尺寸（= 显示尺寸 × 字幕倍数）
    int subOverlayH_ = 0;
    uint64_t subRevision_ = 0; ///< 位图内容版本（未变则不重传纹理）
    double subtitleScale_ = 2.0;  ///< 字幕单独超采样倍数（视频分辨率不跟着放大）

    // GUI 线程独占（GPU 设备与渲染器）
    std::unique_ptr<pipeline::VkContext> vk_;
    pipeline::GpuContext* gpuContext_ = nullptr;  ///< 外部提供的上下文（回读路径可选）
    std::unique_ptr<pipeline::D3D11Context> d3d11Ctx_;  ///< 由窗口设备创建（零拷贝）
#if defined(Q_OS_WIN)
    std::unique_ptr<pipeline::D3D11FramePlanes> framePlanes_;
#endif
    std::atomic<void*> decodeDevice_{nullptr};   ///< 供解码线程取用（同一设备解码+渲染）
    std::atomic<bool> rendererAttempted_{false};
    void* d3d11Device_ = nullptr;
    QQuickWindow* renderWindow_ = nullptr;
    bool zeroCopy_ = false;
    double renderScale_ = 1.0;           ///< 渲染分辨率倍数（超采样）
    int videoWidth_ = 0;
    int videoHeight_ = 0;
    std::atomic<int> surfaceWidth_{0};   ///< 显示区域（物理像素）
    std::atomic<int> surfaceHeight_{0};
    std::unique_ptr<pipeline::PlaceboRenderer> renderer_;
#if defined(Q_OS_WIN)
    pl_tex presentTarget_ = nullptr;   ///< Qt 提供的呈现目标（我们直接渲染进去）
    quintptr presentTexture_ = 0;
    int presentWidth_ = 0;
    int presentHeight_ = 0;
    bool presentBound_ = false;
#endif
    pipeline::RenderSettings settings_;
    pipeline::VideoCaps caps_;
    bool hdrOutput_ = false;
    bool hdrPeakLogged_ = false;
    bool renderFailLogged_ = false;
    bool zeroCopyDisabledLogged_ = false;
    bool renderOnPaint_ = false;   ///< 零拷贝：渲染由场景图渲染线程驱动
    bool renderDebug_ = qEnvironmentVariableIsSet("CPAP_RENDER_DEBUG");
    std::atomic<bool> hwdecDisabled_{false};  ///< 设置里的“硬件解码 = 关闭”
    std::atomic<bool> rendererRequested_{false};  ///< 已向 GUI 线程申请重建渲染器
    /// 渲染状态（renderer_/d3d11Ctx_/presentTarget_）会被 GUI 线程与场景图渲染线程
    /// 交替访问：所有渲染与拆装都在它下面串行，避免打开新文件时拆掉正在使用的 GPU 资源。
    mutable std::recursive_mutex renderMutex_;   ///< const 查询也要能上锁

    QImage lastFrame_;
    std::mutex frameMutex_;
    std::string url_;
};

} // namespace cpap::backend

Q_DECLARE_METATYPE(QImage)
