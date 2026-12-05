// SPDX-License-Identifier: LGPL-2.1-or-later

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#endif
#include "backend/native/native_player.h"

#include <QDebug>
#include <QMetaObject>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <vector>

#include "pipeline/ffmpeg/ffmpeg_audio_decoder.h"
#include "pipeline/ffmpeg/ffmpeg_decoder.h"
#include "pipeline/ffmpeg/ffmpeg_demuxer.h"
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
}

NativePlayer::~NativePlayer()
{
    close();
}

void NativePlayer::attachPresentTarget(quintptr d3d11Texture, int width, int height, bool hdr)
{
#if defined(Q_OS_WIN)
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

void NativePlayer::renderFrameNow()
{
    // 场景图在渲染线程里调用：与 Qt 的 RHI 同线程，D3D11 上下文串行使用。
    if (renderOnPaint_)
        renderPendingFrame();
}

void NativePlayer::renderTick()
{
    // 零拷贝：渲染发生在场景图的绘制里，这里只按需请求重绘。
    if (renderOnPaint_) {
        bool hasFrame = false;
        {
            std::lock_guard<std::mutex> lock(frameMutexQueue_);
            hasFrame = hasPending_;
        }
        if (hasFrame)
            emit requestRepaint();
        return;
    }
    renderPendingFrame();
}

void NativePlayer::setStatusSink(IStatusSink* sink){
    sink_ = sink;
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
    paused_ = false;   // 与 libmpv 一致：打开即播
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
    if (renderTimer_) {
        renderTimer_->stop();
        renderTimer_->deleteLater();
        renderTimer_ = nullptr;
    }
    {
        std::lock_guard<std::mutex> lock(frameMutexQueue_);
        hasPending_ = false;
        pendingFrame_ = pipeline::DecodedFrame{};
    }
    renderer_.reset();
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
    if (audioSink_)
        audioSink_->close();
    audioDecoder_.reset();
    audioSink_.reset();
    decoder_.reset();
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
void NativePlayer::selectSubtitleTrack(int) {}
void NativePlayer::setSubtitleVisible(bool) {}
void NativePlayer::setSubtitleFontSize(int) {}

void NativePlayer::setVideoOption(std::string_view name, std::string_view value)
{
    const std::string key(name);
    const std::string text(value);
    const double num = std::atof(text.c_str());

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
    out.sdrWhiteNits = 203.0;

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
    cfg.preferHardware = true;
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
            qInfo("[cpap] 音频输出: %s %dHz %dch %s", sink->platformTag(), actual.sampleRate,
                  actual.channels, sink->exclusiveMode() ? "(独占)" : "(共享)");
        } else {
            delete sink;
            qWarning("[cpap] 音频输出不可用: %s", audioErr.c_str());
        }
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

        if (seekRequested_.exchange(false)) {
            const int64_t targetMs = seekTargetMs_.load();
            if (demuxer_->seek(targetMs)) {
                decoder_->flush();
                if (audioDecoder_)
                    audioDecoder_->flush();
                if (audioSink_) {
                    audioSink_->flush();
                    audioClockBaseSamples_ = audioSink_->playedSamples();
                    audioClockBaseMs_ = targetMs;
                }
                eofReached_ = false;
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
        }
        packet.data.reset();

        if (!isVideo) {
            if (audioSink_ && audioDecoder_) {
                int got = 0;
                while (audioDecoder_->receive(audioScratch_.data(), 8192, &got) && got > 0) {
                    const long long bytes =
                        static_cast<long long>(got) * audioOutChannels_ * sizeof(float);
                    audioSink_->write(audioScratch_.data(), bytes);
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
        if (!clockStarted_ || stepping) {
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
#if defined(Q_OS_WIN)
    // 硬件解码帧：直接包成 pl_tex 渲染，不做 CPU 下载（4K 时省下每帧 12MB 的拷贝）。
    if (frame.memory == pipeline::FrameMemory::D3D11Texture && d3d11Ctx_ && frame.native.handle) {
        if (!framePlanes_)
            framePlanes_ = std::make_unique<pipeline::D3D11FramePlanes>();
        pipeline::PlaceboRenderer::ExternalPlanes planes{};
        if (framePlanes_->wrap(*d3d11Ctx_, frame.native.handle, frame.native.arraySlice,
                               frame.native.width, frame.native.height, frame.native.bitDepth,
                               &planes)) {
            if (!renderer_->render(frame, &planes, {}, target_, &err)) {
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
        if (!renderer_->render(frame, nullptr, {}, target_, &err)) {
            if (!renderFailLogged_) {
                renderFailLogged_ = true;
                qWarning("[cpap] 渲染失败: %s", err.c_str());
            }
            return;
        }
    }

#if defined(Q_OS_WIN)
    if (zeroCopy_ && presentTarget_) {
        d3d11Ctx_->finish();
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
















