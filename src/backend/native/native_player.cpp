// SPDX-License-Identifier: LGPL-2.1-or-later

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#endif
#include "backend/native/native_player.h"
#include "platform/platform.h"

#include <QDebug>
#include <QMetaObject>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <deque>
#include <vector>

#include "pipeline/ffmpeg/ffmpeg_audio_decoder.h"
#include "pipeline/ffmpeg/ffmpeg_decoder.h"
#include "pipeline/ffmpeg/ffmpeg_demuxer.h"
#include "pipeline/ffmpeg/ffmpeg_subtitle_decoder.h"
#include "pipeline/subtitle/ass_engine.h"
#include "pipeline/subtitle/ass_script.h"
#include "pipeline/subtitle/system_fonts.h"
#if defined(Q_OS_WIN)
#include <QQuickWindow>
#include <QtGui/private/qrhid3d11_p.h>

#include "pipeline/platform/win32/d3d11_context.h"
#include "pipeline/platform/win32/d3d11_frame_planes.h"
#include "pipeline/platform/win32/gpu_video_texture.h"
#include "pipeline/platform/win32/wasapi_sink.h"
#endif
#include "pipeline/vulkan/placebo_renderer.h"
#include "pipeline/vulkan/vk_context.h"

namespace cpap::backend {

namespace {

int64_t steadyMs()
{
    using namespace std::chrono;
    return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}

void sleepMs(int64_t ms)
{
    if (ms <= 0)
        return;
    std::this_thread::sleep_for(std::chrono::milliseconds(ms));
}

/// IEEE 754 binary16 → float（只用于统计 HDR 峰值，避免依赖 Qt 的半精度 API）。
float halfToFloat(quint16 h)
{
    const int sign = (h >> 15) & 0x1;
    const int exponent = (h >> 10) & 0x1f;
    const int mantissa = h & 0x3ff;

    float value = 0.0f;
    if (exponent == 0) {
        value = mantissa == 0 ? 0.0f : std::ldexp(float(mantissa), -24);
    } else if (exponent == 0x1f) {
        value = mantissa == 0 ? INFINITY : NAN;
    } else {
        value = std::ldexp(float(1024 + mantissa), exponent - 25);
    }
    return sign ? -value : value;
}

} // namespace

NativePlayer::NativePlayer(QObject* parent) : QObject(parent)
{
    qRegisterMetaType<QImage>("QImage");
    status_.outputHdr = HdrKind::Sdr;
    // 超采样倍数可用环境变量覆盖（排查/录制用）：CPAP_RENDER_SCALE=2
    if (qEnvironmentVariableIsSet("CPAP_RENDER_SCALE")) {
        const double scale = qEnvironmentVariable("CPAP_RENDER_SCALE").toDouble();
        if (scale >= 1.0 && scale <= 3.0)
            renderScale_ = scale;
    }
    // 字幕超采样倍数（只影响字幕画布）：CPAP_SUBTITLE_SCALE=2
    if (qEnvironmentVariableIsSet("CPAP_SUBTITLE_SCALE")) {
        const double scale = qEnvironmentVariable("CPAP_SUBTITLE_SCALE").toDouble();
        if (scale >= 1.0 && scale <= 3.0)
            subtitleScale_ = scale;
    }
}

NativePlayer::~NativePlayer()
{
    close();
}

void NativePlayer::attachPresentTarget(quintptr d3d11Texture, int width, int height, bool hdr)
{
#if defined(Q_OS_WIN)
    std::lock_guard<std::recursive_mutex> lock(renderMutex_);
    if (!d3d11Ctx_ || !d3d11Texture || width <= 0 || height <= 0)
        return;
    if (presentTexture_ == d3d11Texture && presentWidth_ == width && presentHeight_ == height
        && presentTarget_)
        return;

    if (presentTarget_) {
        pl_tex_destroy(d3d11Ctx_->gpu(), &presentTarget_);
        presentTarget_ = nullptr;
    }

    auto* texture = reinterpret_cast<ID3D11Texture2D*>(d3d11Texture);
    pl_d3d11_wrap_params wrap = {};
    wrap.tex = texture;
    wrap.fmt = hdr ? DXGI_FORMAT_R16G16B16A16_FLOAT : DXGI_FORMAT_R8G8B8A8_UNORM;
    wrap.w = width;
    wrap.h = height;
    presentTarget_ = pl_d3d11_wrap(d3d11Ctx_->gpu(), &wrap);
    if (!presentTarget_) {
        qWarning("[cpap] 无法包装 Qt 的呈现纹理，回落回读路径");
        return;
    }

    presentTexture_ = d3d11Texture;
    presentWidth_ = width;
    presentHeight_ = height;
    target_.native = &presentTarget_;
    target_.width = width;
    target_.height = height;
    target_.colorSpace = hdr ? pipeline::OutputColorSpace::ScRgbLinear
                             : pipeline::OutputColorSpace::SdrRec709;
    target_.peakNits = cpap::platform().displayPeakNits();

    // 渲染改由场景图的渲染线程驱动：libplacebo 与 Qt RHI 共用同一 D3D11 设备时，
    // 必须在同一个线程里串行使用，否则会争用立即上下文而卡死。
    renderOnPaint_ = true;
    qInfo("[cpap] 零拷贝已绑定 Qt 纹理 %dx%d %s（渲染线程驱动）", width, height,
          hdr ? "RGBA16F" : "RGBA8");
#else
    Q_UNUSED(d3d11Texture);
    Q_UNUSED(width);
    Q_UNUSED(height);
    Q_UNUSED(hdr);
#endif
}

void NativePlayer::detachPresentTarget()
{
#if defined(Q_OS_WIN)
    std::lock_guard<std::recursive_mutex> lock(renderMutex_);
    if (!presentTarget_)
        return;
    // Qt 马上要删这张纹理：先让渲染器忘掉它，再销毁我们的包装。
    if (d3d11Ctx_)
        d3d11Ctx_->finish();
    if (renderer_)
        renderer_->flushCache();
    if (d3d11Ctx_)
        pl_tex_destroy(d3d11Ctx_->gpu(), &presentTarget_);
    presentTarget_ = nullptr;
    presentTexture_ = 0;
    presentWidth_ = presentHeight_ = 0;
    presentBound_ = false;
    if (target_.native == static_cast<void*>(&presentTarget_))
        target_.native = nullptr;
#endif
}

bool NativePlayer::presentTargetAttached() const
{
#if defined(Q_OS_WIN)
    std::lock_guard<std::recursive_mutex> lock(renderMutex_);
    return presentTarget_ != nullptr;
#else
    return false;
#endif
}

void NativePlayer::renderFrameNow()
{
    // 场景图在渲染线程里调用：与 Qt 的 RHI 同线程，D3D11 上下文串行使用。
    if (!renderOnPaint_)
        return;
    std::lock_guard<std::recursive_mutex> lock(renderMutex_);
    // 渲染器（以及它创建的 QTimer）只能由 GUI 线程创建：Qt 对象有线程亲和性，
    // 在渲染线程建出来后再由 GUI 线程销毁会直接崩。这里没有渲染器就交给 GUI 线程。
    if (!renderer_) {
        if (!rendererRequested_.exchange(true))
            QMetaObject::invokeMethod(this, [this]() { renderTick(); }, Qt::QueuedConnection);
        return;
    }
    rendererRequested_ = false;
    renderPendingFrame();
}

void NativePlayer::renderTick()
{
    // 打开/切换文件后 GPU 资源是空的：由 GUI 线程补建（不依赖场景图先来绘制）。
    {
        std::lock_guard<std::recursive_mutex> lock(renderMutex_);
        if (running_.load() && !renderer_) {
            std::string err;
            if (!ensureRenderer(&err)) {
                if (!err.empty()) {
                    PlayerStatus st = status();
                    st.state = PlaybackState::Error;
                    st.error = ErrorCode::Internal;
                    st.errorDetail = err;
                    pushStatus(st);
                    running_ = false;
                }
                return;   // 场景图尚未就绪，稍后重试
            }
        }
    }

    // 零拷贝：渲染发生在场景图的绘制里，这里只按需请求重绘。
    if (renderOnPaint_) {
        bool hasFrame = false;
        {
            std::lock_guard<std::mutex> lock(frameMutexQueue_);
            hasFrame = hasPending_;
        }
        if (hasFrame)
            emit requestRepaint();
        else
            rendererRequested_ = false;
        return;
    }
    std::lock_guard<std::recursive_mutex> lock(renderMutex_);
    renderPendingFrame();
}

void NativePlayer::setStatusSink(IStatusSink* sink){
    sink_ = sink;
}

void NativePlayer::startAudioFeeder()
{
    if (!audioSink_ || audioFeederRunning_.load())
        return;
    // 队列上限 ≈2 秒：解码线程永远不被 sink 的阻塞写拖住，最坏情况丢最旧的音频块。
    const size_t bytesPerSecond = size_t(std::max(1, audioOutChannels_))
                                  * size_t(std::max(1, audioOutRate_)) * sizeof(float);
    audioQueueMaxBytes_ = bytesPerSecond * 2;
    audioFeederRunning_ = true;
    audioFeeder_ = std::thread([this] {
        for (;;) {
            std::vector<float> chunk;
            {
                std::unique_lock<std::mutex> lock(audioMutex_);
                audioCv_.wait(lock, [this] { return !audioQueue_.empty() || !audioFeederRunning_; });
                if (!audioFeederRunning_ && audioQueue_.empty())
                    return;
                chunk = std::move(audioQueue_.front());
                audioQueue_.pop_front();
                audioQueuedBytes_ -= chunk.size() * sizeof(float);
            }
            if (audioSink_ && !chunk.empty())
                audioSink_->write(chunk.data(), (long long)(chunk.size() * sizeof(float)));
        }
    });
}

void NativePlayer::stopAudioFeeder()
{
    if (!audioFeederRunning_.exchange(false))
        return;
    audioCv_.notify_all();
    if (audioFeeder_.joinable())
        audioFeeder_.join();
    clearAudioQueue();
}

void NativePlayer::pushAudio(const float* data, int samples)
{
    if (!data || samples <= 0 || !audioFeederRunning_.load())
        return;
    std::lock_guard<std::mutex> lock(audioMutex_);
    audioQueue_.emplace_back(data, data + samples);
    audioQueuedBytes_ += size_t(samples) * sizeof(float);
    // 落后太多就丢最旧的：音频是主时钟，宁可丢一小段也不能让视频等音频。
    while (audioQueuedBytes_ > audioQueueMaxBytes_ && audioQueue_.size() > 1) {
        audioQueuedBytes_ -= audioQueue_.front().size() * sizeof(float);
        audioQueue_.pop_front();
    }
    audioCv_.notify_one();
}

void NativePlayer::clearAudioQueue()
{
    std::lock_guard<std::mutex> lock(audioMutex_);
    audioQueue_.clear();
    audioQueuedBytes_ = 0;
}

void NativePlayer::setSurfaceSize(int width, int height)
{
    if (width <= 0 || height <= 0)
        return;
    surfaceWidth_ = width;
    surfaceHeight_ = height;
}

void NativePlayer::setGpuContext(pipeline::GpuContext* ctx, void* d3d11Device)
{
    gpuContext_ = ctx;
    d3d11Device_ = d3d11Device;
}

void NativePlayer::pushStatus(const PlayerStatus& st)
{
    {
        std::lock_guard<std::mutex> lock(statusMutex_);
        status_ = st;
    }
    // 契约要求 sink 在 UI 线程回调，因此统一转投 GUI 线程。
    QMetaObject::invokeMethod(
        this,
        [this]() {
            PlayerStatus snapshot;
            {
                std::lock_guard<std::mutex> lock(statusMutex_);
                snapshot = status_;
            }
            if (sink_)
                sink_->onStatus(snapshot);
            emit statusChanged();
        },
        Qt::QueuedConnection);
}

PlayerStatus NativePlayer::status() const
{
    std::lock_guard<std::mutex> lock(statusMutex_);
    return status_;
}

bool NativePlayer::open(std::string_view url, std::string* error)
{
    close();
    url_.assign(url.data(), url.size());

    PlayerStatus opening;
    opening.state = PlaybackState::Opening;
    opening.volume = status_.volume;
    opening.muted = status_.muted;
    opening.speed = 1.0;
    pushStatus(opening);

    // 先探测一次：失败可在 UI 线程同步报错。
    pipeline::FfmpegDemuxer probe;
    std::string err;
    if (!probe.open(url_, &err)) {
        PlayerStatus bad = opening;
        bad.state = PlaybackState::Error;
        bad.error = ErrorCode::UnsupportedFormat;
        bad.errorDetail = err;
        pushStatus(bad);
        if (error)
            *error = err;
        return false;
    }

    const auto& info = probe.info();
    const auto* video = info.videoStream();

    PlayerStatus ready;
    ready.state = PlaybackState::Paused;
    ready.durationMs = info.durationMs;
    ready.seekable = info.durationMs > 0;
    ready.volume = status_.volume;
    ready.muted = status_.muted;
    ready.speed = 1.0;
    ready.media.durationMs = info.durationMs;
    ready.media.hasVideo = video != nullptr;
    ready.media.hasAudio = info.hasAudio();
    ready.media.videoCodec = video ? video->codec : std::string();
    ready.media.audioCodec = info.audioStream() ? info.audioStream()->codec : std::string();
    ready.media.audioChannels = info.audioStream() ? info.audioStream()->channels : 0;
    ready.media.audioSampleRate = info.audioStream() ? info.audioStream()->sampleRate : 0;
    if (video) {
        ready.media.width = video->width;
        ready.media.height = video->height;
        ready.media.fps = video->frameRate;
        ready.media.sourceHdr = video->color.transfer == 16 ? HdrKind::Hdr10 : HdrKind::Sdr;
    }
    ready.media.title = url_.substr(url_.find_last_of("/\\") + 1);
    pushStatus(ready);

    if (!video) {
        if (error)
            *error = "没有视频流（音频播放尚未接入）";
        return false;
    }

    seekRequested_ = false;
    seekTargetMs_ = 0;
    stepRequest_ = 1;  // 先出首帧，暂停时也有画面
    stopRequested_ = false;
    paused_ = false;   // 打开即播
    eofReached_ = false;

    // GPU 设备与渲染器在第一个 renderTick 里惰性创建（那时 Qt 场景图已就绪）。
    running_ = true;
    thread_ = std::thread(&NativePlayer::decodeLoop, this);

    // 主动踢一次渲染器：它负责创建 GPU 上下文与 D3D11 设备，
    // 解码线程要用同一个设备（否则只能拷回 CPU）。
    QMetaObject::invokeMethod(this, [this]() { renderTick(); }, Qt::QueuedConnection);
    return true;
}

void NativePlayer::stopThread()
{
    running_ = false;
    stopRequested_ = true;
    frameCv_.notify_all();
    if (thread_.joinable())
        thread_.join();
    stopRendering();
}

void NativePlayer::stopRendering()
{
    std::lock_guard<std::recursive_mutex> lock(renderMutex_);
    if (renderTimer_) {
        renderTimer_->stop();
        renderTimer_->deleteLater();
        renderTimer_ = nullptr;
    }
    {
        std::lock_guard<std::mutex> queueLock(frameMutexQueue_);
        hasPending_ = false;
        pendingFrame_ = pipeline::DecodedFrame{};
    }
#if defined(Q_OS_WIN)
    // GPU 上下文与呈现目标都属于「一次打开」的生命周期：先交还 Qt 的纹理包装，
    // 否则下一会话会拿着上个 pl_gpu 已释放的 pl_tex 继续渲染（违反访问 → 崩溃）。
    detachPresentTarget();
#endif
    renderer_.reset();
    ass_.reset();
    subOverlayW_ = subOverlayH_ = 0;
#if defined(Q_OS_WIN)
    if (d3d11Ctx_ && gpuContext_ == static_cast<pipeline::GpuContext*>(d3d11Ctx_.get()))
        gpuContext_ = nullptr;
    d3d11Ctx_.reset();
#endif
    vk_.reset();
}

void NativePlayer::close()
{
    stopThread();
    stopAudioFeeder();
    if (audioSink_)
        audioSink_->close();
    audioDecoder_.reset();
    audioSink_.reset();
    decoder_.reset();
    if (subDecoder_) {
        subDecoder_->close();
        subDecoder_.reset();
    }
    {
        std::lock_guard<std::mutex> lock(subMutex_);
        subTrackIds_.clear();
        subQueue_.clear();
    }
    subRequestedTrack_ = -1;
    subtitleWanted_ = -1;
    demuxer_.reset();
    std::lock_guard<std::mutex> lock(frameMutex_);
    lastFrame_ = QImage();
}

void NativePlayer::setPaused(bool paused)
{
    paused_ = paused;
    if (audioSink_)
        audioSink_->setPaused(paused);
    PlayerStatus st = status();
    if (st.state == PlaybackState::Error || st.state == PlaybackState::Ended
        || st.state == PlaybackState::Idle)
        return;
    st.state = paused ? PlaybackState::Paused : PlaybackState::Playing;
    pushStatus(st);
}

void NativePlayer::stop()
{
    paused_ = true;
    seekTo(0);
    PlayerStatus st = status();
    st.state = PlaybackState::Paused;
    st.positionMs = 0;
    pushStatus(st);
}

void NativePlayer::seekTo(int64_t ms)
{
    seekTargetMs_ = std::max<int64_t>(0, ms);
    seekRequested_ = true;
}

void NativePlayer::seekBy(int64_t deltaMs)
{
    seekTo(status().positionMs + deltaMs);
}

void NativePlayer::stepFrame(int direction)
{
    paused_ = true;
    stepRequest_ = direction >= 0 ? 1 : -1;
}

void NativePlayer::setVolume(float volume)
{
    PlayerStatus st = status();
    st.volume = clampVolume(volume);
    if (audioSink_)
        audioSink_->setVolume(st.volume);
    pushStatus(st);
}

void NativePlayer::setMuted(bool muted)
{
    PlayerStatus st = status();
    st.muted = muted;
    if (audioSink_)
        audioSink_->setMuted(muted);
    pushStatus(st);
}

void NativePlayer::setSpeed(double speed)
{
    PlayerStatus st = status();
    st.speed = clampSpeed(speed);
    pushStatus(st);
}

void NativePlayer::selectAudioTrack(int) {}

// ---- 字幕 ----
// 界面约定（见 player_backend.h）：id=-2 表示"下一轨"，id<0 表示关闭，
// 其余按 AVStream index 定位轨道。真正切换在解码线程里完成（syncSubtitleTrack），
// 因为字幕包的读取与解封装在同一个线程。
void NativePlayer::selectSubtitleTrack(int id)
{
    int want = -1;
    {
        std::lock_guard<std::mutex> lock(subMutex_);
        if (id == -2) {
            if (subTrackIds_.empty()) {
                want = -1;
            } else {
                const int current = subtitleWanted_.load();
                auto it = std::find(subTrackIds_.begin(), subTrackIds_.end(), current);
                if (it == subTrackIds_.end())
                    want = subTrackIds_.front();
                else if (++it == subTrackIds_.end())
                    want = -1;   // 绕回"关闭"
                else
                    want = *it;
            }
        } else if (id >= 0) {
            want = std::find(subTrackIds_.begin(), subTrackIds_.end(), id) != subTrackIds_.end()
                       ? id
                       : -1;
        }
    }
    subtitleWanted_ = want;
    subtitleTrackResync_ = true;
    PlayerStatus st = status();
    st.subtitleTrackId = want;
    st.subtitleVisible = subtitleVisible_.load() && want >= 0;
    pushStatus(st);
}

void NativePlayer::setSubtitleVisible(bool visible)
{
    subtitleVisible_ = visible;
    PlayerStatus st = status();
    st.subtitleVisible = visible && subtitleWanted_.load() >= 0;
    pushStatus(st);
}

void NativePlayer::setSubtitleFontSize(int points)
{
    if (points <= 0)
        return;
    {
        std::lock_guard<std::mutex> lock(subStyleMutex_);
        if (subStyle_.fontSize == points)
            return;
        subStyle_.fontSize = points;
    }
    // 明文轨道需要按新字号重建脚本（解码线程里有完整事件表）。
    subtitleStyleDirty_ = true;
}

// 明文样式的全部可调项（字号走 setSubtitleFontSize，其余走这里）。
void NativePlayer::setSubtitleOption(std::string_view name, std::string_view value)
{
    const std::string key(name);
    const std::string text(value);
    auto num = [&text](int fallback) {
        return text.empty() ? fallback : std::atoi(text.c_str());
    };
    auto color = [](const std::string& s, int fallback) {
        // 接受 "#RRGGBB" / "0xRRGGBB" / "RRGGBB"
        std::string t = s;
        if (!t.empty() && (t[0] == '#'))
            t.erase(0, 1);
        else if (t.size() > 2 && t[0] == '0' && (t[1] == 'x' || t[1] == 'X'))
            t.erase(0, 2);
        if (t.size() != 6)
            return fallback;
        return int(std::strtol(t.c_str(), nullptr, 16));
    };

    bool changed = false;
    {
        std::lock_guard<std::mutex> lock(subStyleMutex_);
        const pipeline::SubtitleStyle before = subStyle_;
        if (key == "font-family" && !text.empty())
            subStyle_.fontFamily = text;
        else if (key == "primary-color")
            subStyle_.primaryColor = color(text, subStyle_.primaryColor);
        else if (key == "outline-color")
            subStyle_.outlineColor = color(text, subStyle_.outlineColor);
        else if (key == "outline-width")
            subStyle_.outline = std::clamp(num(subStyle_.outline), 0, 8);
        else if (key == "shadow")
            subStyle_.shadow = std::clamp(num(subStyle_.shadow), 0, 8);
        else if (key == "bold")
            subStyle_.bold = (text == "1" || text == "true");
        else if (key == "italic")
            subStyle_.italic = (text == "1" || text == "true");
        else if (key == "alignment")
            subStyle_.alignment = std::clamp(num(subStyle_.alignment), 1, 9);
        else if (key == "margin-v")
            subStyle_.marginV = std::clamp(num(subStyle_.marginV), 0, 200);
        changed = !(subStyle_ == before);
    }
    // ASS/SSA 轨道按脚本自身样式渲染，样式变化只对明文轨道生效（解码线程重建脚本）。
    if (changed)
        subtitleStyleDirty_ = true;
}

/// 字幕超采样倍数：只放大 libass 的光栅化画布，视频渲染目标尺寸不变。
void NativePlayer::setSubtitleRenderScale(double scale)
{
    const double clamped = std::clamp(scale, 1.0, 3.0);
    if (std::abs(clamped - subtitleScale_) < 0.001)
        return;
    subtitleScale_ = clamped;
    subRevision_ = 0;   // 画布变化 → 重传
    qInfo("[cpap] 字幕渲染倍数 = %.2fx（视频渲染分辨率不变）", subtitleScale_);
}

pipeline::SubtitleStyle NativePlayer::subtitleStyle() const
{
    std::lock_guard<std::mutex> lock(subStyleMutex_);
    return subStyle_;
}

void NativePlayer::enqueueSubtitle(SubCommand cmd)
{
    std::lock_guard<std::mutex> lock(subMutex_);
    subQueue_.push_back(std::move(cmd));
}

void NativePlayer::drainSubtitleQueue()
{
    std::deque<SubCommand> queue;
    {
        std::lock_guard<std::mutex> lock(subMutex_);
        queue.swap(subQueue_);
    }
    if (queue.empty() && !ass_)
        return;

    if (!ass_) {
        ass_ = std::make_unique<pipeline::AssEngine>();
        std::string err;
        if (!ass_->init(&err)) {
            qWarning("[cpap] 字幕渲染器初始化失败: %s", err.c_str());
            ass_.reset();
            assFailed_ = true;
            return;
        }
        ass_->setLogLevel(qEnvironmentVariableIsSet("CPAP_SUBTITLE_DEBUG") ? 4 : 2);
        const bool debug = qEnvironmentVariableIsSet("CPAP_SUBTITLE_DEBUG");
        ass_->setLogSink([debug](int level, const std::string& message) {
            // libass: 0=fatal 1=err 2=warn 4=info（fontselect 在 info 级）
            if (debug)
                qInfo("[libass] %s", message.c_str());
            else if (level <= 2)
                qWarning("[libass] %s", message.c_str());
        });
        // Windows 由 libass 的 DirectWrite 提供者枚举；其他平台在这里补字体文件。
        const std::vector<std::string> fonts = pipeline::platformFontFiles();
        for (const std::string& path : fonts)
            ass_->addFontFile(path);
        if (!fonts.empty())
            qInfo("[cpap] 已注册 %zu 个系统字体文件", fonts.size());
    }

    ass_->setDefaultFontFamily(subtitleStyle().fontFamily);

    for (SubCommand& cmd : queue) {
        switch (cmd.kind) {
        case SubCommand::Kind::Font:
            if (!ass_->addFont(cmd.text, cmd.bytes.data(), cmd.bytes.size()))
                qWarning("[cpap] 内嵌字体注册失败: %s", cmd.text.c_str());
            break;
        case SubCommand::Kind::Header: {
            std::string err;
            if (!ass_->loadHeader(cmd.text, &err))
                qWarning("[cpap] 载入 ASS 头部失败: %s", err.c_str());
            else
                qInfo("[cpap] 字幕轨道已载入（ASS/SSA，脚本样式原样渲染）");
            break;
        }
        case SubCommand::Kind::Script: {
            std::string err;
            if (!ass_->loadScript(cmd.text, &err))
                qWarning("[cpap] 载入 ASS 脚本失败: %s", err.c_str());
            else
                qInfo("[cpap] 字幕轨道已载入（明文，使用当前字体样式）");
            break;
        }
        case SubCommand::Kind::Event:
            ass_->addEvent(cmd.event.chunk, cmd.event.startMs, cmd.event.durationMs);
            break;
        case SubCommand::Kind::Flush:
            ass_->flush();
            break;
        }
    }
}

void NativePlayer::appendSubtitleOverlay(int64_t ptsMs,
                                         std::vector<pipeline::OverlayLayer>* out)
{
    if (!out || !ass_ || !subtitleVisible_.load())
        return;
    // 显示尺寸 = 渲染目标尺寸；存储尺寸 = 视频像素（决定 PlayRes 的换算基准）。
    const int w = target_.width > 0 ? target_.width : videoWidth_;
    const int h = target_.height > 0 ? target_.height : videoHeight_;
    if (w <= 0 || h <= 0)
        return;

    // 字幕单独超采样：libass 在 (显示尺寸 × 倍数) 的画布上光栅化，
    // 视频渲染目标保持原尺寸不变，最后由 GPU 把位图采样缩进字幕矩形。
    const double scale = subtitleScale_ > 0.0 ? subtitleScale_ : 1.0;
    const int sw = int(std::lround(w * scale));
    const int sh = int(std::lround(h * scale));
    if (sw != subOverlayW_ || sh != subOverlayH_) {
        ass_->setStorageSize(videoWidth_ > 0 ? videoWidth_ : w,
                             videoHeight_ > 0 ? videoHeight_ : h);
        ass_->setFrameSize(sw, sh);
        subOverlayW_ = sw;
        subOverlayH_ = sh;
        subRevision_ = 0;   // 画布变了，位图必须重传
    }

    const pipeline::SubtitleBitmap* bmp = nullptr;
    bool changed = false;
    ass_->render(ptsMs, &bmp, &changed);
    if (!bmp || bmp->empty())
        return;
    if (changed || subRevision_ == 0)
        subRevision_++;

    pipeline::OverlayLayer layer;
    layer.kind = pipeline::OverlayLayer::Kind::Bitmap;
    // 位图像素（可能大于显示尺寸）与显示矩形分开给：GPU 负责缩小。
    layer.pixelWidth = bmp->width;
    layer.pixelHeight = bmp->height;
    layer.width = std::max(1, int(std::lround(bmp->width / scale)));
    layer.height = std::max(1, int(std::lround(bmp->height / scale)));
    layer.x = int(std::lround(bmp->x / scale));
    layer.y = int(std::lround(bmp->y / scale));
    layer.stride = bmp->width * 4;
    layer.pixels = bmp->pixels.data();
    layer.revision = subRevision_;
    out->push_back(layer);
}

void NativePlayer::pushSubtitleTrackLoaded()
{
    if (!subDecoder_ || !subDecoder_->valid())
        return;
    SubCommand cmd;
    if (subDecoder_->isAss()) {
        cmd.kind = SubCommand::Kind::Header;
        cmd.text = subDecoder_->header();
    } else {
        cmd.kind = SubCommand::Kind::Script;
        cmd.text = subDecoder_->buildScript(subtitleStyle());
    }
    enqueueSubtitle(std::move(cmd));
}

void NativePlayer::syncSubtitleTrack()
{
    const int want = subtitleWanted_.load();
    if (want == subRequestedTrack_ && !subtitleTrackResync_.exchange(false))
        return;
    subRequestedTrack_ = want;
    subtitleTrackResync_ = false;

    if (subDecoder_) {
        subDecoder_->close();
        subDecoder_.reset();
    }
    // 换轨/关闭：让渲染线程先清空旧轨道的事件。
    SubCommand flush;
    flush.kind = SubCommand::Kind::Flush;
    enqueueSubtitle(std::move(flush));

    if (want >= 0 && demuxer_) {
        demuxer_->selectSubtitleStream(want);
        auto decoder = std::make_unique<pipeline::FfmpegSubtitleDecoder>();
        std::string err;
        if (!decoder->openStream(*demuxer_, want, &err)) {
            qWarning("[cpap] 打开字幕轨失败: %s", err.c_str());
            subDecoder_.reset();
        } else if (decoder->isBitmap()) {
            qWarning("[cpap] 位图字幕（PGS/DVD）暂不支持，已忽略");
            subDecoder_.reset();
        } else {
            subDecoder_ = std::move(decoder);
            pushSubtitleTrackLoaded();
        }
    }

    PlayerStatus st = status();
    st.subtitleTrackCount = int(subTrackIds_.size());
    st.subtitleTrackId = subDecoder_ ? want : -1;
    st.subtitleVisible = subtitleVisible_.load() && subDecoder_ != nullptr;
    pushStatus(st);
}

void NativePlayer::setVideoOption(std::string_view name, std::string_view value)
{
    const std::string key(name);
    const std::string text(value);
    const double num = std::atof(text.c_str());

    if (key == "hwdec") {
        // 界面里的“硬件解码”选项：no / none / 0 → 纯软件解码（其余一律自动）。
        const bool disable = text == "no" || text == "none" || text == "0"
                             || text == "false" || text == "off";
        if (disable == hwdecDisabled_.load())
            return;
        hwdecDisabled_ = disable;
        qInfo("[cpap] 硬件解码设置 = %s（下一次打开文件生效）", disable ? "关闭" : "自动");
        return;
    }

    if (key == "render-scale") {
        // 超采样倍数只影响渲染目标尺寸（视频缩放 + 字幕都在这个分辨率上完成）。
        const double scale = std::clamp(num > 0.0 ? num : 1.0, 1.0, 3.0);
        if (std::abs(scale - renderScale_) < 0.001)
            return;
        renderScale_ = scale;
        qInfo("[cpap] 渲染分辨率倍数 = %.2fx", renderScale_);
        return;
    }

    if (key == "subtitle-render-scale") {
        setSubtitleRenderScale(num > 0.0 ? num : 1.0);
        return;
    }

    if (key == "scale")
        settings_.scale.upscaler = text;
    else if (key == "dscale")
        settings_.scale.downscaler = text;
    else if (key == "cscale")
        settings_.scale.chroma = text;
    else if (key == "scale-antiring")
        settings_.scale.antiring = num;
    else if (key == "deband")
        settings_.deband.enabled = num >= 0.5;
    else if (key == "deband-iterations")
        settings_.deband.iterations = int(num);
    else if (key == "deband-threshold")
        settings_.deband.threshold = num;
    else if (key == "deband-grain")
        settings_.deband.grain = num;
    else if (key == "dither")
        settings_.detail.dither = text;
    else if (key == "tone-mapping")
        settings_.toneMapping = text;
    else if (key == "gamma")
        settings_.adjust.gamma = num;
    else if (key == "contrast")
        settings_.adjust.contrast = num;
    else if (key == "brightness")
        settings_.adjust.brightness = num;
    else if (key == "saturation")
        settings_.adjust.saturation = num;
    else if (key == "hue")
        settings_.adjust.hue = num;
    else if (key == "sharpen")
        settings_.detail.sharpen = num;
    else
        return;

    // 渲染器持有 settings_ 的副本（只在 init() 时拷贝），必须把改动推过去，
    // 否则播放中调滤镜/调色只改了本地副本，画面（含 HDR 输出）完全不变。
    if (renderer_)
        renderer_->updateSettings(settings_);
}

FrameImage NativePlayer::grabFrame()
{
    FrameImage out;
    std::lock_guard<std::mutex> lock(frameMutex_);
    if (lastFrame_.isNull())
        return out;

    const QImage img = lastFrame_.convertToFormat(QImage::Format_ARGB32);
    out.width = img.width();
    out.height = img.height();
    out.stride = img.width() * 4;
    out.data.resize(size_t(out.stride) * size_t(out.height));
    std::memcpy(out.data.data(), img.constBits(), out.data.size());
    return out;
}


bool NativePlayer::ensureRenderer(std::string* err)
{
    if (renderer_)
        return true;
    rendererAttempted_.store(true);

#if defined(Q_OS_WIN)
    // 零拷贝：用 Qt 场景图**实际使用**的 D3D11 设备创建 pl_gpu，
    // 这样纹理才能被 QRhi 直接采样（设备不一致会崩溃，已实测）。
    if (zeroCopy_) {
        if (!renderWindow_ || !renderWindow_->rhi())
            return false;  // 场景图还没就绪，下个 tick 再试
        // 只有 D3D11 后端才有 ID3D11Device；其他后端必须回落，否则会误解释句柄。
        const QByteArray backend = renderWindow_->rhi()->backendName();
        if (backend != QByteArrayLiteral("D3D11")) {
            qWarning("[cpap] 场景图后端是 %s，零拷贝仅支持 D3D11，回落回读路径",
                     backend.constData());
            zeroCopy_ = false;
            emit zeroCopyUnavailable();
            return startRendering(err);
        }
        auto* handles = static_cast<QRhiD3D11NativeHandles*>(
            const_cast<QRhiNativeHandles*>(renderWindow_->rhi()->nativeHandles()));
        if (!handles || !handles->dev) {
            qWarning("[cpap] 取不到 QRhi 的 D3D11 设备，回落回读路径");
            zeroCopy_ = false;
        } else {
            d3d11Ctx_ = std::make_unique<pipeline::D3D11Context>();
            std::string devErr;
            if (!d3d11Ctx_->createFromDevice(handles->dev, &devErr)) {
                qWarning("[cpap] 零拷贝初始化失败，回落回读: %s", devErr.c_str());
                d3d11Ctx_.reset();
                zeroCopy_ = false;
            } else {
                gpuContext_ = d3d11Ctx_.get();
                d3d11Device_ = handles->dev;
                // 让解码线程用同一个设备解码（硬件帧才能零拷贝进渲染器）。
                decodeDevice_.store(handles->dev);
                qInfo("[cpap] 零拷贝就绪：使用 Qt 的 D3D11 设备 %p", handles->dev);
            }
        }
    }
#endif

    return startRendering(err);
}

bool NativePlayer::startRendering(std::string* err)
{
    // GPU 设备与渲染器只在 GUI 线程创建和销毁：
    // D3D11 设备被两个线程同时使用会卡死，因此渲染一律在 GUI 线程的定时器里做。
    const int width = status_.media.width > 0 ? status_.media.width : 1280;
    const int height = status_.media.height > 0 ? status_.media.height : 720;

    pipeline::OutputSpec out;
    out.width = width;
    out.height = height;
    out.colorSpace = hdrOutput_ ? pipeline::OutputColorSpace::ScRgbLinear
                                : pipeline::OutputColorSpace::SdrRec709;
    out.bitDepth = hdrOutput_ ? 16 : 8;
    out.hdrSupported = hdrOutput_;
    out.sdrWhiteNits = cpap::platform().displaySdrWhiteNits();
    out.peakNits = cpap::platform().displayPeakNits();

    if (!gpuContext_) {
        vk_ = std::make_unique<pipeline::VkContext>();
        pipeline::VkContextOptions vkOpts;
        vkOpts.swapchainColorspace = true;
        if (!vk_->create(vkOpts, err)) {
            *err = "Vulkan: " + *err;
            return false;
        }
    }

    renderer_ = std::make_unique<pipeline::PlaceboRenderer>();
    pipeline::GpuContext* gpuCtx = gpuContext_ ? gpuContext_ : vk_.get();
    if (!renderer_->init(settings_, out, gpuCtx, err)) {
        *err = "渲染器: " + *err;
        return false;
    }

    target_ = pipeline::RenderTarget{};
    target_.width = out.width;
    target_.height = out.height;
    target_.bitDepth = out.bitDepth;
    target_.colorSpace = out.colorSpace;
    target_.peakNits = out.peakNits;

#if defined(Q_OS_WIN)
    if (zeroCopy_ && presentTarget_) {
        // 零拷贝：直接渲染进 Qt 创建并持有的纹理。
        target_.native = &presentTarget_;
        target_.width = presentWidth_;
        target_.height = presentHeight_;
        qInfo("[cpap] 零拷贝呈现：Qt 纹理 %dx%d %s", presentWidth_, presentHeight_,
              hdrOutput_ ? "RGBA16F(scRGB)" : "RGBA8");
    }
#endif

    if (!renderTimer_) {
        renderTimer_ = new QTimer(this);
        // 约 120Hz 的渲染节拍：真正的帧率由 PTS/音频时钟决定。
        renderTimer_->setInterval(8);
        connect(renderTimer_, &QTimer::timeout, this, &NativePlayer::renderTick);
        renderTimer_->start();
    }

    videoWidth_ = out.width;
    videoHeight_ = out.height;
    if (zeroCopy_)
        emit videoFormatKnown(out.width, out.height, hdrOutput_);
    return true;
}

void NativePlayer::decodeLoop()
{
    std::string err;

    demuxer_ = std::make_unique<pipeline::FfmpegDemuxer>();
    if (!demuxer_->open(url_, &err)) {
        PlayerStatus st = status();
        st.state = PlaybackState::Error;
        st.error = ErrorCode::UnsupportedFormat;
        st.errorDetail = err;
        pushStatus(st);
        running_ = false;
        return;
    }

    const auto* video = demuxer_->info().videoStream();
    if (!video) {
        running_ = false;
        return;
    }

    pipeline::DecoderConfig cfg;
    cfg.preferHardware = !hwdecDisabled_.load();
    if (hwdecDisabled_.load())
        qInfo("[cpap] 硬件解码已关闭（设置 video/hwdec=no），使用软件解码");
    // 零拷贝：等渲染器就绪后取同一个 D3D11 设备，解码帧不再拷回 CPU。
    // 现状：硬件帧直通（D3D11 视频视图包裹）在该驱动上 pl_render_image 失败，
    // 因此默认关闭，用 CPAP_HW_FRAME_PASSTHROUGH=1 可开启试验。
    if (zeroCopy_ && qEnvironmentVariableIsSet("CPAP_HW_FRAME_PASSTHROUGH")) {
        for (int i = 0; i < 500; i++) {
            if (decodeDevice_.load())
                break;
            if (rendererAttempted_.load() && !decodeDevice_.load())
                break;  // 已尝试但拿不到设备（非 D3D11 后端等），按 CPU 路径走
            sleepMs(10);
        }
        if (void* dev = decodeDevice_.load()) {
            cfg.passthroughHwFrames = true;
            cfg.hwDevice = dev;
            qInfo("[cpap] 硬件帧直通已启用（解码与渲染同一 D3D11 设备）");
        }
    }
    decoder_ = std::make_unique<pipeline::FfmpegDecoder>();
    if (!decoder_->openStream(*demuxer_, cfg, &err)) {
        PlayerStatus st = status();
        st.state = PlaybackState::Error;
        st.error = ErrorCode::DecoderUnavailable;
        st.errorDetail = err;
        pushStatus(st);
        running_ = false;
        return;
    }

    // ---- 音频输出（平台实现：Windows WASAPI）----
    if (demuxer_->info().hasAudio()) {
        int preferredRate = 48000;
        int preferredChannels = 2;
        if (const auto* a = demuxer_->info().audioStream()) {
            preferredRate = a->sampleRate > 0 ? a->sampleRate : 48000;
            preferredChannels = a->channels > 0 ? a->channels : 2;
        }
        auto* sink = new pipeline::WasapiSink();
        pipeline::AudioFormat want;
        want.sampleRate = preferredRate;
        want.channels = preferredChannels;
        want.sampleFormat = pipeline::AudioSampleFormat::F32;
        std::string audioErr;
        if (sink->open(want, &audioErr)) {
            audioSink_.reset(sink);
            const pipeline::AudioFormat actual = sink->actualFormat();
            audioDecoder_ = std::make_unique<pipeline::FfmpegAudioDecoder>();
            std::string decErr;
            if (!audioDecoder_->open(*demuxer_, actual.sampleRate, actual.channels, &decErr))
                audioDecoder_.reset();
            audioScratch_.resize(size_t(actual.channels) * 8192);
            audioOutChannels_ = actual.channels;
            audioOutRate_ = actual.sampleRate;
            startAudioFeeder();
            qInfo("[cpap] 音频输出: %s %dHz %dch %s", sink->platformTag(), actual.sampleRate,
                  actual.channels, sink->exclusiveMode() ? "(独占)" : "(共享)");
        } else {
            delete sink;
            qWarning("[cpap] 音频输出不可用: %s", audioErr.c_str());
        }
    }

    // ---- 字幕：内嵌字体（mkv 附件）+ 默认轨道 ----
    {
        std::vector<pipeline::MediaAttachment> attachments;
        if (!demuxer_->readAttachments(&attachments))
            qWarning("[cpap] 内嵌附件读取不完整（已拿 %zu 个）", attachments.size());
        if (!attachments.empty()) {
            qInfo("[cpap] 已提取 %zu 个内嵌附件（字体）", attachments.size());
            for (pipeline::MediaAttachment& a : attachments) {
                SubCommand cmd;
                cmd.kind = SubCommand::Kind::Font;
                cmd.text = a.name;
                cmd.bytes = std::move(a.data);
                enqueueSubtitle(std::move(cmd));
            }
        }

        std::vector<int> ids;
        for (const pipeline::SubtitleStreamInfo& s : demuxer_->info().subtitle) {
            if (s.bitmap) {
                qInfo("[cpap] 跳过位图字幕轨 #%d（%s）", s.index, s.codec.c_str());
                continue;
            }
            ids.push_back(s.index);
        }
        const int defaultId =
            demuxer_->info().defaultSubtitle >= 0
                    && demuxer_->info().defaultSubtitle < int(demuxer_->info().subtitle.size())
                ? demuxer_->info().subtitle[size_t(demuxer_->info().defaultSubtitle)].index
                : -1;
        {
            std::lock_guard<std::mutex> lock(subMutex_);
            subTrackIds_ = ids;
        }
        subTrackListReady_ = true;
        subtitleWanted_ = !ids.empty() ? defaultId : -1;
        subRequestedTrack_ = -2;   // 强制建立默认轨道
        syncSubtitleTrack();
    }

    // ---- 能力声明（UI 只读） ----
    caps_.decoder = decoder_->kind() == pipeline::DecoderKind::FFmpegHw
                        ? pipeline::DecoderKind::FFmpegHw
                        : pipeline::DecoderKind::FFmpegSw;
    caps_.renderer = pipeline::RendererKind::VulkanPlacebo;
    caps_.sink = pipeline::SinkKind::SceneTexture;
    caps_.sceneTexture = true;
    caps_.playableOverlay = true;
    caps_.hdrPassthrough = hdrOutput_;
    caps_.hdrToSdrToneMap = true;
    caps_.scrgb = hdrOutput_;
    caps_.maxBitDepth = hdrOutput_ ? 16 : 8;
    caps_.detail = QStringLiteral("ffmpeg-%1 / libplacebo / %2 / %3")
                       .arg(QString::fromStdString(decoder_->hwTag()),
                            hdrOutput_ ? QStringLiteral("scRGB-FP16") : QStringLiteral("SDR"),
                            video->color.transfer == 16 ? QStringLiteral("HDR源")
                                                        : QStringLiteral("SDR源"));

    PlayerStatus st = status();
    st.state = paused_.load() ? PlaybackState::Paused : PlaybackState::Playing;
    st.hwdecActive = decoder_->kind() == pipeline::DecoderKind::FFmpegHw;
    st.outputHdr = hdrOutput_ ? HdrKind::Hdr10 : HdrKind::Sdr;
    pushStatus(st);

    while (running_.load()) {
        if (stopRequested_.load())
            break;

        // 字幕换轨（界面点「下一字幕轨」/隐藏）
        if (subtitleTrackResync_.load() || subtitleWanted_.load() != subRequestedTrack_)
            syncSubtitleTrack();

        // 明文样式的字号变了：用解码线程里累积的事件重建成整份脚本。
        if (subtitleStyleDirty_.exchange(false) && subDecoder_ && !subDecoder_->isAss())
            pushSubtitleTrackLoaded();

        if (seekRequested_.exchange(false)) {
            const int64_t targetMs = seekTargetMs_.load();
            if (demuxer_->seek(targetMs)) {
                decoder_->flush();
                if (audioDecoder_)
                    audioDecoder_->flush();
                if (subDecoder_) {
                    // 事件从关键帧重新投递；重建轨道即可丢掉跳转前的内容。
                    subDecoder_->clearEvents();
                    pushSubtitleTrackLoaded();
                }
                if (audioSink_) {
                    audioSink_->flush();
                    clearAudioQueue();
                    audioClockBaseSamples_ = audioSink_->playedSamples();
                    audioClockBaseMs_ = targetMs;
                }
                eofReached_ = false;
                clockRebase_ = true;   // 下一帧按它自己的 PTS 重建时钟基准
                // 跳转前残留的那一帧已经不该显示了：直接丢掉，避免拿旧 pts 去比较。
                {
                    std::lock_guard<std::mutex> queueLock(frameMutexQueue_);
                    hasPending_ = false;
                    pendingFrame_ = pipeline::DecodedFrame{};
                }
                frameCv_.notify_all();
                // 暂停时也要出这一帧：让渲染节拍放行一次。
                stepRequest_ = 1;
                PlayerStatus s = status();
                s.positionMs = targetMs;
                s.state = paused_.load() ? PlaybackState::Paused : PlaybackState::Playing;
                pushStatus(s);
            }
            continue;
        }

        if (paused_.load() && stepRequest_.load() == 0) {
            sleepMs(5);
            continue;
        }

        pipeline::Packet packet;
        if (!demuxer_->readPacket(&packet)) {
            if (demuxer_->eof()) {
                eofReached_ = true;
                break;
            }
            sleepMs(2);
            continue;
        }

        const bool isVideo = packet.streamIndex == video->index;
        if (isVideo) {
            decoder_->sendPacket(&packet);
        } else if (audioDecoder_ && packet.streamIndex == audioDecoder_->streamIndex()) {
            audioDecoder_->sendPacket(&packet);
        } else if (subDecoder_ && packet.streamIndex == subDecoder_->streamIndex()) {
            std::vector<pipeline::SubtitleEvent> events;
            subDecoder_->decode(packet, &events);
            for (pipeline::SubtitleEvent& e : events) {
                SubCommand cmd;
                cmd.kind = SubCommand::Kind::Event;
                cmd.event = std::move(e);
                enqueueSubtitle(std::move(cmd));
            }
            packet.data.reset();
            continue;
        }
        packet.data.reset();

        if (!isVideo) {
            if (audioSink_ && audioDecoder_) {
                int got = 0;
                while (audioDecoder_->receive(audioScratch_.data(), 8192, &got) && got > 0) {
                    // 只入队：sink 的阻塞写交给音频线程，解码线程不能被它拖住。
                    pushAudio(audioScratch_.data(), got * std::max(1, audioOutChannels_));
                }
            }
            continue;
        }

        pipeline::DecodedFrame frame;
        if (!decoder_->receiveFrame(&frame))
            continue;

        // 交接给 GUI 线程渲染：同一时刻只保留一帧（背压，避免解码跑飞）。
        std::unique_lock<std::mutex> lock(frameMutexQueue_);
        frameCv_.wait(lock, [this] { return !hasPending_ || !running_; });
        if (!running_)
            break;
        pendingFrame_ = frame;
        hasPending_ = true;
        lock.unlock();
        QMetaObject::invokeMethod(this, [this]() { renderTick(); }, Qt::QueuedConnection);
    }

    // 通知 GUI：解码结束（剩余帧会在 renderTick 里播完）。
    if (running_.load())
        QMetaObject::invokeMethod(this, [this]() { renderTick(); }, Qt::QueuedConnection);
}

void NativePlayer::renderPendingFrame()
{
    if (!running_.load()) {
        if (renderTimer_)
            renderTimer_->stop();
        return;
    }

    if (!renderer_) {
        std::string err;
        if (!ensureRenderer(&err)) {
            if (!err.empty()) {
                PlayerStatus st = status();
                st.state = PlaybackState::Error;
                st.error = ErrorCode::Internal;
                st.errorDetail = err;
                pushStatus(st);
                running_ = false;
            }
            return;  // 场景图尚未就绪，稍后重试
        }
    }

#if defined(Q_OS_WIN)
    // 场景图可能比播放器晚创建：在拿到呈现目标前，每拍都把格式再发一次。
    if (zeroCopy_ && !presentTarget_ && videoWidth_ > 0)
        emit videoFormatKnown(videoWidth_, videoHeight_, hdrOutput_);
#endif

    // 显示区域与渲染目标：非零拷贝时由这里决定（回读图像 = 目标尺寸）；
    // 零拷贝时目标由 Qt 的纹理尺寸决定（含超采样倍数）。
    if (!zeroCopy_) {
        const int sw = surfaceWidth_.load();
        const int sh = surfaceHeight_.load();
        const int baseW = sw > 0 ? sw : videoWidth_;
        const int baseH = sh > 0 ? sh : videoHeight_;
        if (baseW > 0 && baseH > 0) {
            const int wantW = int(std::lround(baseW * renderScale_));
            const int wantH = int(std::lround(baseH * renderScale_));
            if (wantW != target_.width || wantH != target_.height) {
                target_.width = wantW;
                target_.height = wantH;
                qInfo("[cpap] 渲染目标 %dx%d（%.2fx）", wantW, wantH, renderScale_);
            }
        }
    }

    // 音频时钟（或单调时钟）决定这一帧是否该显示。
    const bool stepping = stepRequest_.load() != 0;
    if (paused_.load() && !stepping)
        return;

    pipeline::DecodedFrame frame;
    {
        std::lock_guard<std::mutex> lock(frameMutexQueue_);
        if (!hasPending_) {
            if (eofReached_.load()) {
                PlayerStatus s = status();
                s.state = PlaybackState::Ended;
                pushStatus(s);
                running_ = false;
            }
            return;
        }

        const int64_t pts = pendingFrame_.ptsMs;
        if (!clockStarted_ || stepping || clockRebase_.exchange(false)) {
            clockStarted_ = true;
            clockBase_ = steadyMs();
            ptsBase_ = pts;
            if (audioSink_) {
                audioClockBaseSamples_ = audioSink_->playedSamples();
                audioClockBaseMs_ = pts;
            }
        }

        if (audioSink_ && !stepping) {
            const long long played = audioSink_->playedSamples();
            const int64_t audioMs = audioClockBaseMs_.load()
                                    + (played - audioClockBaseSamples_.load()) * 1000
                                          / qMax(1, audioOutRate_);
            if (pts > audioMs + 5) {
                // 还没到时间：保留这一帧，下个 tick 再看。
                return;
            }
            if (pts < audioMs - 80) {
                // 太晚了：丢弃，追赶音频。
                if (renderDebug_)
                    qInfo("[cpap] 丢帧 pts=%lld 音频=%lld", (long long)pts, (long long)audioMs);
                hasPending_ = false;
                pendingFrame_ = pipeline::DecodedFrame{};
                frameCv_.notify_all();
                return;
            }
        } else if (!stepping) {
            const int64_t deadline = clockBase_ + (pts - ptsBase_);
            if (deadline > steadyMs() + 2)
                return;
        }

        frame = pendingFrame_;
        hasPending_ = false;
        pendingFrame_ = pipeline::DecodedFrame{};
    }
    frameCv_.notify_all();

    if (stepping)
        stepRequest_ = 0;

    std::string err;
    [[maybe_unused]] const int64_t renderStartMs = steadyMs();
    // 字幕叠加层与视频同一次渲染：HDR/色调映射/缩放对两者一致，且位于 QML 浮层之下。
    drainSubtitleQueue();
    std::vector<pipeline::OverlayLayer> overlays;
    appendSubtitleOverlay(frame.ptsMs, &overlays);
    [[maybe_unused]] const int64_t afterSubMs = steadyMs();

#if defined(Q_OS_WIN)
    // 硬件解码帧：直接包成 pl_tex 渲染，不做 CPU 下载（4K 时省下每帧 12MB 的拷贝）。
    if (frame.memory == pipeline::FrameMemory::D3D11Texture && d3d11Ctx_ && frame.native.handle) {
        if (!framePlanes_)
            framePlanes_ = std::make_unique<pipeline::D3D11FramePlanes>();
        pipeline::PlaceboRenderer::ExternalPlanes planes{};
        if (framePlanes_->wrap(*d3d11Ctx_, frame.native.handle, frame.native.arraySlice,
                               frame.native.width, frame.native.height, frame.native.bitDepth,
                               &planes)) {
            if (!renderer_->render(frame, &planes, overlays, target_, &err)) {
                if (!renderFailLogged_) {
                    renderFailLogged_ = true;
                    qWarning("[cpap] 硬件帧渲染失败: %s", err.c_str());
                }
                return;
            }
        } else {
            return;
        }
    } else
#endif
    {
        if (!renderer_->render(frame, nullptr, overlays, target_, &err)) {
            if (!renderFailLogged_) {
                renderFailLogged_ = true;
                qWarning("[cpap] 渲染失败: %s", err.c_str());
            }
            return;
        }
    }

#if defined(Q_OS_WIN)
    if (zeroCopy_ && presentTarget_) {
        const int64_t finStart = steadyMs();
        d3d11Ctx_->finish();
        if (renderDebug_)
            qInfo("[cpap] 呈现 pts=%lld 字幕=%lldms 渲染=%lldms 完成=%lldms",
                  (long long)frame.ptsMs, (long long)(afterSubMs - renderStartMs),
                  (long long)(finStart - afterSubMs), (long long)(steadyMs() - finStart));
        emit framePresented();
        const int64_t nowMs = steadyMs();
        if (nowMs - lastStatusPush_ > 200) {
            lastStatusPush_ = nowMs;
            PlayerStatus s = status();
            s.positionMs = frame.ptsMs;
            pushStatus(s);
        }
        return;
    }
#endif

    std::vector<uint8_t> pixels;
    int w = 0;
    int h = 0;
    pipeline::PlaceboRenderer::PixelFormat pixelFormat;
    if (!renderer_->readbackFrame(&pixels, &w, &h, &pixelFormat, &err))
        return;

    const bool fp16 = pixelFormat == pipeline::PlaceboRenderer::PixelFormat::Rgba16F;
    QImage image(w, h, fp16 ? QImage::Format_RGBA16FPx4 : QImage::Format_RGBA8888);
    if (image.isNull())
        return;
    const int bytesPerPixel = fp16 ? 8 : 4;
    for (int y = 0; y < h; y++) {
        std::memcpy(image.scanLine(y),
                    pixels.data() + size_t(y) * size_t(w) * size_t(bytesPerPixel),
                    size_t(w) * size_t(bytesPerPixel));
    }
    {
        std::lock_guard<std::mutex> lock(frameMutex_);
        lastFrame_ = image;
    }

    if (hdrOutput_ && !hdrPeakLogged_) {
        hdrPeakLogged_ = true;
        const auto* half = reinterpret_cast<const quint16*>(pixels.data());
        float peak = 0.0f;
        const size_t count = size_t(w) * size_t(h) * 4;
        for (size_t i = 0; i < count; i++)
            peak = std::max(peak, halfToFloat(half[i]));
        qInfo("[cpap] HDR 输出峰值 = %.3f（>1.0 表示存在高于 SDR 白点的高光）", peak);
    }

    emit frameReady(image);

    const int64_t now = steadyMs();
    if (now - lastStatusPush_ > 200) {
        lastStatusPush_ = now;
        if (audioSink_ && qEnvironmentVariableIsSet("CPAP_AUDIO_DEBUG")) {
            const long long played = audioSink_->playedSamples();
            const int64_t audioMs =
                audioClockBaseMs_.load()
                + (played - audioClockBaseSamples_.load()) * 1000 / qMax(1, audioOutRate_);
            qInfo("[cpap] 音频诊断: played=%lld 样本 audioMs=%lld videoPts=%lld 缓冲=%.2fs",
                  played, (long long)audioMs, (long long)frame.ptsMs,
                  audioSink_->bufferedSeconds());
        }
        PlayerStatus s = status();
        s.positionMs = frame.ptsMs;
        pushStatus(s);
    }
}

} // namespace cpap::backend
