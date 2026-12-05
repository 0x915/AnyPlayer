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

void NativePlayer::setStatusSink(IStatusSink* sink)
{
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

    // GPU 设备与渲染器都在 GUI 线程创建/使用（D3D11 同设备跨线程会卡死）。
    {
        std::string renderErr;
        if (!startRendering(&renderErr)) {
            PlayerStatus st = status();
            st.state = PlaybackState::Error;
            st.error = ErrorCode::Internal;
            st.errorDetail = renderErr;
            pushStatus(st);
            return false;
        }
    }

    running_ = true;
    thread_ = std::thread(&NativePlayer::decodeLoop, this);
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
    gpuTexture_.reset();
    zeroCopyTarget_ = nullptr;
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
    if (gpuContext_ && d3d11Device_) {
        gpuTexture_ = std::make_unique<pipeline::GpuVideoTexture>();
        if (!gpuTexture_->create(*gpuContext_, d3d11Device_, out.width, out.height, hdrOutput_,
                                 err)) {
            *err = "零拷贝纹理: " + *err;
            return false;
        }
        zeroCopyTarget_ = gpuTexture_->placeboTexture();
        target_.native = &zeroCopyTarget_;
        qInfo("[cpap] 零拷贝呈现：D3D11 %dx%d %s", out.width, out.height,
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

void NativePlayer::renderTick()
{
    if (!running_.load() || !renderer_) {
        if (renderTimer_)
            renderTimer_->stop();
        return;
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
    if (!renderer_->render(frame, nullptr, {}, target_, &err))
        return;

#if defined(Q_OS_WIN)
    if (gpuTexture_ && gpuTexture_->valid()) {
        gpuTexture_->finishWrites();
        emit frameTextureReady(quintptr(gpuTexture_->d3d11Texture()), target_.width, target_.height,
                               hdrOutput_);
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


