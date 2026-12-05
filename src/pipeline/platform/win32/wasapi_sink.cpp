// SPDX-License-Identifier: LGPL-2.1-or-later
#include "pipeline/platform/win32/wasapi_sink.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <audioclient.h>
#include <mmdeviceapi.h>
#include <ksmedia.h>
#include <objbase.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace cpap::pipeline {

namespace {

template <typename T>
void safeRelease(T** p)
{
    if (*p) {
        (*p)->Release();
        *p = nullptr;
    }
}

/// 16 位 PCM 格式：独占模式下优先 float32，其次 16bit。
WAVEFORMATEXTENSIBLE makeFormat(int sampleRate, int channels, bool float32)
{
    WAVEFORMATEXTENSIBLE wf{};
    wf.Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE;
    wf.Format.nChannels = WORD(channels);
    wf.Format.nSamplesPerSec = DWORD(sampleRate);
    wf.Format.wBitsPerSample = WORD(float32 ? 32 : 16);
    wf.Format.nBlockAlign = WORD(wf.Format.nChannels * wf.Format.wBitsPerSample / 8);
    wf.Format.nAvgBytesPerSec = wf.Format.nSamplesPerSec * wf.Format.nBlockAlign;
    wf.Format.cbSize = sizeof(WAVEFORMATEXTENSIBLE) - sizeof(WAVEFORMATEX);
    wf.Samples.wValidBitsPerSample = wf.Format.wBitsPerSample;
    wf.dwChannelMask = channels == 1   ? SPEAKER_FRONT_CENTER
                       : channels == 2 ? (SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT)
                                       : KSAUDIO_SPEAKER_5POINT1;
    wf.SubFormat = float32 ? KSDATAFORMAT_SUBTYPE_IEEE_FLOAT : KSDATAFORMAT_SUBTYPE_PCM;
    return wf;
}

} // namespace

struct WasapiSink::Impl {
    IMMDeviceEnumerator* enumerator = nullptr;
    IMMDevice* device = nullptr;
    IAudioClient* client = nullptr;
    IAudioRenderClient* render = nullptr;
    IAudioClock* clock = nullptr;
    HANDLE event = nullptr;
    UINT32 bufferFrames = 0;
};

WasapiSink::WasapiSink() = default;

WasapiSink::~WasapiSink()
{
    close();
    delete impl_;
    impl_ = nullptr;
}

bool WasapiSink::open(const AudioFormat& format, std::string* err)
{
    close();
    if (!impl_)
        impl_ = new Impl();

    HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const bool comInitialized = SUCCEEDED(hr);

    hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                          __uuidof(IMMDeviceEnumerator),
                          reinterpret_cast<void**>(&impl_->enumerator));
    if (FAILED(hr)) {
        if (err)
            *err = "WASAPI: 无法创建设备枚举器";
        return false;
    }

    hr = impl_->enumerator->GetDefaultAudioEndpoint(eRender, eConsole, &impl_->device);
    if (FAILED(hr)) {
        if (err)
            *err = "WASAPI: 没有可用的默认播放设备";
        close();
        return false;
    }

    hr = impl_->device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr,
                                 reinterpret_cast<void**>(&impl_->client));
    if (FAILED(hr)) {
        if (err)
            *err = "WASAPI: 无法激活 IAudioClient";
        close();
        return false;
    }

    const int channels = std::clamp(format.channels, 1, 8);
    const int rate = format.sampleRate > 0 ? format.sampleRate : 48000;

    // ---- 首选独占模式（最高保真）----
    WAVEFORMATEXTENSIBLE wf = makeFormat(rate, channels, true);
    REFERENCE_TIME defaultPeriod = 0;
    REFERENCE_TIME minPeriod = 0;
    if (SUCCEEDED(impl_->client->GetDevicePeriod(&defaultPeriod, &minPeriod))) {
        if (defaultPeriod <= 0)
            defaultPeriod = 100000;  // 10ms
    } else {
        defaultPeriod = 100000;
    }
    // 独占模式：时长为 4 个设备周期，周期必须等于设备默认周期（事件驱动）。
    const REFERENCE_TIME duration = defaultPeriod * 4;
    bool opened = false;
    if (format.bitstream == AudioBitstream::None) {
        // 依次尝试：源格式 → 48k/2ch → 192k/2ch（都是 float32）。
        struct Candidate {
            int rate;
            int channels;
        };
        const Candidate candidates[] = {
            {rate, channels},
            {48000, 2},
            {192000, 2},
            {96000, 2},
        };
        for (const auto& c : candidates) {
            WAVEFORMATEXTENSIBLE cwf = makeFormat(c.rate, c.channels, true);
            HRESULT support = impl_->client->IsFormatSupported(
                AUDCLNT_SHAREMODE_EXCLUSIVE,
                reinterpret_cast<WAVEFORMATEX*>(&cwf), nullptr);
            if (FAILED(support))
                continue;
            hr = impl_->client->Initialize(AUDCLNT_SHAREMODE_EXCLUSIVE,
                                            AUDCLNT_STREAMFLAGS_EVENTCALLBACK, duration,
                                            defaultPeriod,
                                            reinterpret_cast<WAVEFORMATEX*>(&cwf), nullptr);
            if (SUCCEEDED(hr)) {
                exclusive_ = true;
                opened = true;
                actual_ = format;
                actual_.sampleFormat = AudioSampleFormat::F32;
                actual_.channels = c.channels;
                actual_.sampleRate = c.rate;
                actual_.exclusive = true;
                break;
            }
        }
        if (!opened) {
            std::fprintf(stderr,
                         "[cpap] WASAPI 独占模式不可用（源 %dHz/%dch），回落共享模式\n", rate,
                         channels);
        }
    }

    // ---- 回落共享模式（设备混音格式）----
    if (!opened) {
        WAVEFORMATEX* mix = nullptr;
        hr = impl_->client->GetMixFormat(&mix);
        if (FAILED(hr) || !mix) {
            if (err)
                *err = "WASAPI: 无法获取设备混音格式";
            close();
            return false;
        }
        hr = impl_->client->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_EVENTCALLBACK,
                                       0, 0, mix, nullptr);
        if (FAILED(hr)) {
            CoTaskMemFree(mix);
            if (err)
                *err = "WASAPI: 初始化失败（共享模式）";
            close();
            return false;
        }
        actual_ = format;
        actual_.sampleRate = int(mix->nSamplesPerSec);
        actual_.channels = int(mix->nChannels);
        actual_.exclusive = false;
        actual_.sampleFormat = (mix->wBitsPerSample == 32) ? AudioSampleFormat::F32
                                                           : AudioSampleFormat::S16;
        CoTaskMemFree(mix);
        exclusive_ = false;
    }

    hr = impl_->client->GetBufferSize(&impl_->bufferFrames);
    if (FAILED(hr)) {
        if (err)
            *err = "WASAPI: 无法获取缓冲大小";
        close();
        return false;
    }

    hr = impl_->client->GetService(__uuidof(IAudioRenderClient),
                                   reinterpret_cast<void**>(&impl_->render));
    if (FAILED(hr)) {
        if (err)
            *err = "WASAPI: 无法获取渲染接口";
        close();
        return false;
    }

    if (SUCCEEDED(impl_->client->GetService(__uuidof(IAudioClock),
                                            reinterpret_cast<void**>(&impl_->clock)))) {
        // 时钟用于 A/V 同步；不可用时退化为帧计数。
    }

    impl_->event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (!impl_->event || FAILED(impl_->client->SetEventHandle(impl_->event))) {
        if (err)
            *err = "WASAPI: 事件初始化失败";
        close();
        return false;
    }

    sampleRate_ = actual_.sampleRate;
    bytesPerFrame_ = actual_.channels * (actual_.sampleFormat == AudioSampleFormat::F32 ? 4 : 2);

    const size_t capacityBytes = size_t(sampleRate_) * size_t(bytesPerFrame_) / 2;  // 500ms
    ring_.assign(capacityBytes, 0);
    readPos_ = writePos_ = used_ = 0;
    framesRendered_ = 0;

    hr = impl_->client->Start();
    if (FAILED(hr)) {
        if (err)
            *err = "WASAPI: 启动失败";
        close();
        return false;
    }

    running_ = true;
    thread_ = std::thread(&WasapiSink::renderLoop, this);

    (void)comInitialized;
    return true;
}

void WasapiSink::close()
{
    running_ = false;
    ringCv_.notify_all();
    if (thread_.joinable())
        thread_.join();

    if (impl_ && impl_->client)
        impl_->client->Stop();
    if (impl_ && impl_->event) {
        CloseHandle(impl_->event);
        impl_->event = nullptr;
    }
    if (impl_) {
        safeRelease(&impl_->clock);
        safeRelease(&impl_->render);
        safeRelease(&impl_->client);
        safeRelease(&impl_->device);
        safeRelease(&impl_->enumerator);
    }
    ring_.clear();
    readPos_ = writePos_ = used_ = 0;
    exclusive_ = false;
}

void WasapiSink::renderLoop()
{
    const UINT32 frameBytes = UINT32(bytesPerFrame_);
    while (running_) {
        if (WaitForSingleObject(impl_->event, 100) != WAIT_OBJECT_0)
            continue;

        UINT32 padding = 0;
        if (FAILED(impl_->client->GetCurrentPadding(&padding)))
            continue;

        UINT32 available = impl_->bufferFrames - padding;
        if (available == 0)
            continue;

        BYTE* buffer = nullptr;
        if (FAILED(impl_->render->GetBuffer(available, &buffer)))
            continue;

        size_t filled = 0;
        {
            std::lock_guard<std::mutex> lock(ringMutex_);
            filled = std::min<size_t>(available, used_ / frameBytes);
            size_t remaining = filled * frameBytes;
            while (remaining > 0) {
                const size_t chunk = std::min(remaining, ring_.size() - readPos_);
                std::memcpy(buffer + (filled * frameBytes - remaining),
                            ring_.data() + readPos_, chunk);
                readPos_ = (readPos_ + chunk) % ring_.size();
                remaining -= chunk;
            }
            used_ -= filled * frameBytes;
        }
        if (filled < available)
            std::memset(buffer + filled * frameBytes, 0, (available - filled) * frameBytes);

        if (paused_ || muted_ || volume_ <= 0.0001) {
            if (muted_ || volume_ <= 0.0001 || paused_)
                std::memset(buffer, 0, available * frameBytes);
        } else if (volume_ < 0.9999) {
            const bool f32 = actual_.sampleFormat == AudioSampleFormat::F32;
            const size_t samples = size_t(available) * size_t(actual_.channels);
            const float gain = float(volume_.load());
            if (f32) {
                auto* p = reinterpret_cast<float*>(buffer);
                for (size_t i = 0; i < samples; i++)
                    p[i] *= gain;
            } else {
                auto* p = reinterpret_cast<int16_t*>(buffer);
                for (size_t i = 0; i < samples; i++)
                    p[i] = int16_t(float(p[i]) * gain);
            }
        }

        impl_->render->ReleaseBuffer(available, 0);
        framesRendered_ += available;
        ringCv_.notify_all();
    }
}

long long WasapiSink::write(const void* data, long long bytes)
{
    if (!running_ || !data || bytes <= 0)
        return 0;

    const auto* src = static_cast<const uint8_t*>(data);
    long long written = 0;
    while (written < bytes && running_) {
        std::unique_lock<std::mutex> lock(ringMutex_);
        ringCv_.wait_for(lock, std::chrono::milliseconds(20), [&] {
            return used_ < ring_.size() || !running_;
        });
        const size_t space = ring_.size() - used_;
        if (space == 0)
            continue;
        const size_t chunk = std::min<size_t>(size_t(bytes - written), space);
        size_t remaining = chunk;
        while (remaining > 0) {
            const size_t part = std::min(remaining, ring_.size() - writePos_);
            std::memcpy(ring_.data() + writePos_, src + written, part);
            writePos_ = (writePos_ + part) % ring_.size();
            remaining -= part;
            written += part;
            used_ += part;
        }
    }
    return written;
}

void WasapiSink::flush()
{
    std::lock_guard<std::mutex> lock(ringMutex_);
    readPos_ = writePos_ = used_ = 0;
}

void WasapiSink::setPaused(bool paused)
{
    paused_ = paused;
}

void WasapiSink::setVolume(double volume)
{
    volume_ = std::clamp(volume / 100.0, 0.0, 1.0);
}

void WasapiSink::setMuted(bool muted)
{
    muted_ = muted;
}

long long WasapiSink::playedSamples() const
{
    if (impl_ && impl_->clock) {
        UINT64 position = 0;
        UINT64 qpc = 0;
        if (SUCCEEDED(impl_->clock->GetPosition(&position, &qpc))) {
            // IAudioClock 的 position 以设备采样率为单位（100ns 换算已由驱动处理）。
            const long long frames = framesRendered_ - impl_->bufferFrames;  // 扣掉未播出的缓冲
            // 直接用帧计数减去缓冲中未播放的部分更稳定。
            return std::max<long long>(0, frames);
        }
    }
    return std::max<long long>(0, framesRendered_.load() - impl_->bufferFrames);
}

double WasapiSink::bufferedSeconds() const
{
    std::lock_guard<std::mutex> lock(ringMutex_);
    return double(used_) / double(std::max(1, bytesPerFrame_)) / double(sampleRate_);
}

} // namespace cpap::pipeline



