// SPDX-License-Identifier: LGPL-2.1-or-later
#include "backend/native/native_player.h"

#include <QDebug>
#include <QMetaObject>

#include <algorithm>
#include <chrono>
#include <cstring>
#include <vector>

#include "pipeline/ffmpeg/ffmpeg_decoder.h"
#include "pipeline/ffmpeg/ffmpeg_demuxer.h"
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
    running_ = true;
    thread_ = std::thread(&NativePlayer::runLoop, this);
    return true;
}

void NativePlayer::stopThread()
{
    running_ = false;
    stopRequested_ = true;
    if (thread_.joinable())
        thread_.join();
}

void NativePlayer::close()
{
    stopThread();
    decoder_.reset();
    demuxer_.reset();
    renderer_.reset();
    vk_.reset();
    std::lock_guard<std::mutex> lock(frameMutex_);
    lastFrame_ = QImage();
}

void NativePlayer::setPaused(bool paused)
{
    paused_ = paused;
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
    pushStatus(st);
}

void NativePlayer::setMuted(bool muted)
{
    PlayerStatus st = status();
    st.muted = muted;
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

void NativePlayer::runLoop()
{
    std::string err;

    // ---- Vulkan 设备 + 渲染器 ----
    vk_ = std::make_unique<pipeline::VkContext>();
    pipeline::VkContextOptions vkOpts;
    vkOpts.shareWithQt = false;  // 离屏渲染，呈现走回读
    if (!vk_->create(vkOpts, &err)) {
        PlayerStatus st = status();
        st.state = PlaybackState::Error;
        st.error = ErrorCode::Internal;
        st.errorDetail = "Vulkan: " + err;
        pushStatus(st);
        running_ = false;
        return;
    }

    // ---- 解封装 + 解码 ----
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

    pipeline::OutputSpec out;
    out.width = video->width;
    out.height = video->height;
    out.colorSpace = pipeline::OutputColorSpace::SdrRec709;
    out.bitDepth = 8;
    out.sdrWhiteNits = 203.0;

    renderer_ = std::make_unique<pipeline::PlaceboVkRenderer>();
    if (!renderer_->init(settings_, out, vk_.get(), &err)) {
        PlayerStatus st = status();
        st.state = PlaybackState::Error;
        st.error = ErrorCode::Internal;
        st.errorDetail = "渲染器: " + err;
        pushStatus(st);
        running_ = false;
        return;
    }

    // ---- 能力声明（UI 只读） ----
    caps_.decoder = decoder_->kind() == pipeline::DecoderKind::FFmpegHw
                        ? pipeline::DecoderKind::FFmpegHw
                        : pipeline::DecoderKind::FFmpegSw;
    caps_.renderer = pipeline::RendererKind::VulkanPlacebo;
    caps_.sink = pipeline::SinkKind::SceneTexture;
    caps_.sceneTexture = true;
    caps_.playableOverlay = true;
    caps_.hdrPassthrough = false;
    caps_.hdrToSdrToneMap = true;
    caps_.maxBitDepth = 16;
    caps_.detail = QStringLiteral("ffmpeg-%1 / vulkan+libplacebo / scene-texture / %2")
                       .arg(QString::fromStdString(decoder_->hwTag()),
                            video->color.transfer == 16 ? QStringLiteral("HDR→SDR")
                                                        : QStringLiteral("SDR"));

    PlayerStatus st = status();
    st.state = paused_.load() ? PlaybackState::Paused : PlaybackState::Playing;
    st.hwdecActive = decoder_->kind() == pipeline::DecoderKind::FFmpegHw;
    st.outputHdr = HdrKind::Sdr;
    pushStatus(st);

    pipeline::RenderTarget target;
    target.width = out.width;
    target.height = out.height;
    target.bitDepth = 8;
    target.colorSpace = pipeline::OutputColorSpace::SdrRec709;

    // ---- 播放循环 ----
    int64_t clockBase = 0;
    int64_t ptsBase = 0;
    int64_t lastStatusPush = 0;
    bool started = false;

    while (running_.load()) {
        if (stopRequested_.load())
            break;

        if (seekRequested_.exchange(false)) {
            const int64_t targetMs = seekTargetMs_.load();
            if (demuxer_->seek(targetMs)) {
                decoder_->flush();
                started = false;
                PlayerStatus s = status();
                s.positionMs = targetMs;
                pushStatus(s);
            }
            continue;
        }

        if (paused_.load() && stepRequest_.load() == 0) {
            sleepMs(10);
            continue;
        }

        pipeline::Packet packet;
        if (!demuxer_->readPacket(&packet)) {
            if (demuxer_->eof()) {
                PlayerStatus s = status();
                s.state = PlaybackState::Ended;
                pushStatus(s);
                running_ = false;
                break;
            }
            sleepMs(2);
            continue;
        }

        const bool isVideo = packet.streamIndex == video->index;
        if (isVideo)
            decoder_->sendPacket(&packet);
        packet.data.reset();

        if (!isVideo)
            continue;

        pipeline::DecodedFrame frame;
        if (!decoder_->receiveFrame(&frame))
            continue;

        // 时钟：无音频时用单调时钟按 PTS 节流。
        if (!started) {
            started = true;
            clockBase = steadyMs();
            ptsBase = frame.ptsMs;
        }
        if (stepRequest_.load() != 0) {
            stepRequest_ = 0;
            clockBase = steadyMs() - (frame.ptsMs - ptsBase);
        } else if (!paused_.load()) {
            const int64_t deadline = clockBase + (frame.ptsMs - ptsBase);
            const int64_t wait = deadline - steadyMs();
            if (wait > 0)
                sleepMs(std::min<int64_t>(wait, 200));
        }

        const int64_t t0 = steadyMs();
        (void)t0;
        if (!renderer_->render(frame, nullptr, {}, target, &err))
            continue;
        const int64_t t1 = steadyMs();

        std::vector<uint8_t> rgba;
        int w = 0;
        int h = 0;
        if (!renderer_->readbackRgba8(&rgba, &w, &h, &err))
            continue;
        const int64_t t2 = steadyMs();

        QImage image(rgba.data(), w, h, w * 4, QImage::Format_RGBA8888);
        const QImage copy = image.copy();
        {
            std::lock_guard<std::mutex> lock(frameMutex_);
            lastFrame_ = copy;
        }
        emit frameReady(copy);  // 跨线程：自动 queued

        const int64_t now = steadyMs();
        if (now - lastStatusPush > 200) {
            lastStatusPush = now;
            PlayerStatus s = status();
            s.positionMs = frame.ptsMs;
            pushStatus(s);
        }
    }
}

} // namespace cpap::backend


