// SPDX-License-Identifier: LGPL-2.1-or-later
#include "cpap/backend/mpv/mpv_player.h"

#include <mpv/client.h>

#include "cpap/core/log.h"

#include <QFileInfo>
#include <QDebug>
#include <QMetaObject>
#include <QString>
#include <QThread>

#include <cstring>

#ifdef _WIN32
#include <windows.h>
#endif

namespace cpap {

namespace {

std::string freeString(char* s) {
    if (!s) return {};
    std::string out(s);
    mpv_free(s);
    return out;
}

std::string getString(mpv_handle* h, const char* name) {
    return freeString(mpv_get_property_string(h, name));
}

bool getFlag(mpv_handle* h, const char* name, bool* value) {
    int flag = 0;
    if (mpv_get_property(h, name, MPV_FORMAT_FLAG, &flag) < 0) return false;
    *value = flag != 0;
    return true;
}

bool getInt(mpv_handle* h, const char* name, int64_t* value) {
    return mpv_get_property(h, name, MPV_FORMAT_INT64, value) >= 0;
}

bool getDouble(mpv_handle* h, const char* name, double* value) {
    return mpv_get_property(h, name, MPV_FORMAT_DOUBLE, value) >= 0;
}

HdrKind detectHdr(mpv_handle* h) {
    const std::string gamma = getString(h, "video-params/gamma");
    const std::string primaries = getString(h, "video-params/primaries");
    const bool wide = primaries == "bt.2020" || primaries == "bt2020";
    if ((gamma == "pq" || gamma == "st2084") && wide) return HdrKind::Hdr10;
    if (gamma == "hlg") return HdrKind::Hdr10;
    return HdrKind::Sdr;
}

HdrKind detectOutputHdr(mpv_handle* h) {
    const std::string gamma = getString(h, "video-out-params/gamma");
    const std::string primaries = getString(h, "video-out-params/primaries");
    if (gamma.empty() && primaries.empty()) return HdrKind::Unknown;
    const bool wide = primaries == "bt.2020" || primaries == "bt2020";
    if ((gamma == "pq" || gamma == "st2084") && wide) return HdrKind::Hdr10;
    if (gamma == "hlg") return HdrKind::Hdr10;
    return HdrKind::Sdr;
}

int64_t parseTrackId(mpv_handle* h, const char* name) {
    const std::string s = getString(h, name);
    if (s.empty() || s == "no" || s == "auto") return -1;
    try {
        return std::stoll(s);
    } catch (...) {
        return -1;
    }
}

} // namespace

MpvPlayer::MpvPlayer(QObject* parent) : QObject(parent) {
    mpv_ = mpv_create();
    if (!mpv_) return;

    // 与初始化路径无关的通用选项
    mpv_set_option_string(mpv_, "hwdec", "auto-safe");
    mpv_set_option_string(mpv_, "vd-lavc-dr", "yes");
    mpv_set_option_string(mpv_, "keep-open", "yes");
    mpv_set_option_string(mpv_, "idle", "yes");
    mpv_set_option_string(mpv_, "terminal", "no");
    mpv_set_option_string(mpv_, "input-default-bindings", "no");
    mpv_set_option_string(mpv_, "input-vo-keyboard", "no");
    mpv_set_option_string(mpv_, "osc", "no");
    mpv_set_option_string(mpv_, "osd-level", "0");
    mpv_set_option_string(mpv_, "audio-client-name", "cpAnyPlayer");
    mpv_set_option_string(mpv_, "keepaspect", "yes");
    mpv_set_option_string(mpv_, "video-unscaled", "no");
    mpv_set_option_string(mpv_, "panscan", "0.0");
    mpv_set_option_string(mpv_, "sub-auto", "fuzzy");

    // 诊断用：环境变量 CPAP_MPV_OPT="key=value;key=value" 可在 initialize 之前覆盖 mpv 选项，
    // 便于定位解码/渲染相关的问题（例如 CPAP_MPV_OPT="hwdec=no;d3d11-flip=yes"）。
    const QByteArray optionOverrides = qgetenv("CPAP_MPV_OPT");
    if (!optionOverrides.isEmpty()) {
        const QList<QByteArray> pairs = optionOverrides.split(';');
        for (const QByteArray& pair : pairs) {
            const int eq = pair.indexOf('=');
            if (eq <= 0) continue;
            const QByteArray key = pair.left(eq).trimmed();
            const QByteArray value = pair.mid(eq + 1).trimmed();
            if (key.isEmpty()) continue;
            mpv_set_option_string(mpv_, key.constData(), value.constData());
            cpap::logMessage(cpap::LogLevel::Debug, "cpap",
                             ("mpv option override: " + pair).constData());
        }
    }

    status_.state = PlaybackState::Idle;
    status_.volume = 100.0f;
    status_.speed = 1.0;
    status_.outputHdr = HdrKind::Sdr;

    positionTimer_.setInterval(100);
    positionTimer_.setTimerType(Qt::CoarseTimer);
    QObject::connect(&positionTimer_, &QTimer::timeout, this, [this] { publish(); });

    // 运行状态采样：每 5 秒一行，发行版日志里能直接看出是否硬解、是否丢帧、CPU 多少。
    statsTimer_.setInterval(5000);
    statsTimer_.setTimerType(Qt::VeryCoarseTimer);
    QObject::connect(&statsTimer_, &QTimer::timeout, this, [this] { logRuntimeStats(); });
    statsTimer_.start();
}

MpvPlayer::~MpvPlayer() {
    positionTimer_.stop();
    if (mpv_) {
        mpv_set_wakeup_callback(mpv_, nullptr, nullptr);
        if (initialized_) {
            mpv_terminate_destroy(mpv_);
        } else {
            mpv_destroy(mpv_);
        }
        mpv_ = nullptr;
    }
}

void MpvPlayer::setStatusSink(IStatusSink* sink) {
    sink_ = sink;
}

void MpvPlayer::initializeNative(quintptr windowId) {
    if (!mpv_ || initialized_) return;
    nativeMode_ = true;

    const std::string wid = std::to_string(static_cast<unsigned long long>(windowId));
    mpv_set_option_string(mpv_, "wid", wid.c_str());
    mpv_set_option_string(mpv_, "vo", "gpu-next");

    // 效果面后端：默认 D3D11（Windows HDR10 已验证）；
    // CPAP_MPV_GPU=vulkan 时走 Vulkan（winvk），用于跨平台后处理验证。
    const QByteArray gpu = qgetenv("CPAP_MPV_GPU").toLower();
    if (gpu == "vulkan") {
        mpv_set_option_string(mpv_, "gpu-api", "vulkan");
        mpv_set_option_string(mpv_, "gpu-context", "winvk");
        qInfo() << "[cpap] mpv GPU backend: vulkan (winvk)";
    } else {
        mpv_set_option_string(mpv_, "gpu-api", "d3d11");
        mpv_set_option_string(mpv_, "gpu-context", "d3d11");
        qInfo() << "[cpap] mpv GPU backend: d3d11";
    }

    // HDR 直通：由 mpv 自建 10bit 交换链并把色彩空间提示给显示器
    mpv_set_option_string(mpv_, "target-colorspace-hint", "yes");
    mpv_set_option_string(mpv_, "hdr-compute-peak", "yes");
    mpv_set_option_string(mpv_, "tone-mapping", "bt.2390");

    finishInit(true);
}

bool MpvPlayer::initializeAndroidSurface(quintptr surfaceWid, int width, int height,
                                         bool vulkan) {
    if (!mpv_ || initialized_) return initialized_;
    nativeMode_ = true;

    const std::string wid = std::to_string(static_cast<unsigned long long>(surfaceWid));
    mpv_set_option_string(mpv_, "wid", wid.c_str());
    mpv_set_option_string(mpv_, "vo", "gpu-next");

    if (vulkan) {
        mpv_set_option_string(mpv_, "gpu-api", "vulkan");
        mpv_set_option_string(mpv_, "gpu-context", "androidvk");
        qInfo() << "[cpap] mpv GPU backend: vulkan (androidvk)";
    } else {
        mpv_set_option_string(mpv_, "gpu-api", "opengl");
        mpv_set_option_string(mpv_, "gpu-context", "android");
        mpv_set_option_string(mpv_, "opengl-es", "yes");
        qInfo() << "[cpap] mpv GPU backend: opengl es (android surface)";
    }

    // 有 Surface 时尝试零拷贝 MediaCodec（HW+）；失败由 mpv 报错。
    mpv_set_option_string(mpv_, "hwdec", "mediacodec");

    if (width > 0 && height > 0) {
        const std::string size = std::to_string(width) + "x" + std::to_string(height);
        mpv_set_option_string(mpv_, "android-surface-size", size.c_str());
    }

    mpv_set_option_string(mpv_, "target-colorspace-hint", "yes");
    mpv_set_option_string(mpv_, "hdr-compute-peak", "yes");
    mpv_set_option_string(mpv_, "tone-mapping", "bt.2390");

    return finishInit(true);
}

void MpvPlayer::initializeRenderApi() {
    if (!mpv_ || initialized_) return;
    nativeMode_ = false;

    mpv_set_option_string(mpv_, "vo", "libmpv");
    mpv_set_option_string(mpv_, "gpu-api", "opengl");
    mpv_set_option_string(mpv_, "target-colorspace-hint", "no");
    finishInit(false);
}

bool MpvPlayer::finishInit(bool flushPending) {
    if (initialized_) return true;
    if (!mpv_) return false;

    if (mpv_initialize(mpv_) < 0) {
        qWarning() << "[cpap] mpv_initialize failed";
        return false;
    }
    initialized_ = true;
    qInfo() << "[cpap] mpv_initialize ok";

    mpv_set_wakeup_callback(mpv_, [](void* ctx) {
        auto* self = static_cast<MpvPlayer*>(ctx);
        QMetaObject::invokeMethod(self, [self] { self->processEvents(); }, Qt::QueuedConnection);
    }, this);
    mpv_request_log_messages(mpv_, "info");

    // 应用初始化前缓存的命令
    setVolume(pendingVolume_);
    setMuted(pendingMuted_);
    setSpeed(pendingSpeed_);
    setSubtitleFontSize(pendingSubFontSize_);
    for (const auto& [prop, val] : pendingSubOptions_) {
        if (mpv_set_property_string(mpv_, prop.c_str(), val.c_str()) < 0) {
            const char* cmd[] = {"set", prop.c_str(), val.c_str(), nullptr};
            mpv_command(mpv_, cmd);
        }
    }
    setSubtitleVisible(pendingSubVisible_);
    if (pendingAudioTrack_ != -1000) selectAudioTrack(pendingAudioTrack_);
    if (pendingSubTrack_ != -1000) selectSubtitleTrack(pendingSubTrack_);
    if (hasPendingSeek_) {
        hasPendingSeek_ = false;
        seekTo(pendingSeekMs_);
    }
    if (pendingPaused_) setPaused(true);

    if (flushPending && pendingOpen_) {
        pendingOpen_ = false;
        const std::string url = pendingUrl_;
        pendingUrl_.clear();
        std::string error;
        loadFile(url, &error);
    }
    return true;
}

bool MpvPlayer::open(std::string_view url, std::string* error) {
    qInfo() << "[cpap] mpv open enter";
    if (!mpv_) {
        if (error) *error = "libmpv 未初始化";
        return false;
    }
    if (url.empty()) {
        if (error) *error = "empty url";
        return false;
    }

    status_ = PlayerStatus{};
    status_.state = PlaybackState::Opening;
    status_.seekable = true;
    status_.volume = pendingVolume_;
    status_.muted = pendingMuted_;
    status_.speed = pendingSpeed_;
    publish();

    if (!initialized_ || (!nativeMode_ && !renderReady_)) {
        qInfo() << "[cpap] mpv defer open initialized" << initialized_
                << "renderReady" << renderReady_;
        pendingOpen_ = true;
        pendingUrl_ = std::string(url);
        pendingPaused_ = false;
        positionTimer_.start();
        return true;
    }

    return loadFile(url, error);
}

bool MpvPlayer::loadFile(std::string_view url, std::string* error) {
    const char* cmd[] = {"loadfile", nullptr, "replace", nullptr};
    const std::string file(url);
    cmd[1] = file.c_str();
    const int rc = mpv_command(mpv_, cmd);
    qInfo() << "[cpap] loadfile rc" << rc << QString::fromStdString(file);
    if (rc < 0) {
        if (error) *error = mpv_error_string(rc);
        status_.state = PlaybackState::Error;
        status_.error = ErrorCode::Internal;
        status_.errorDetail = error ? *error : "";
        cpap::logMessage(cpap::LogLevel::Error, "mpv",
                         (std::string("loadfile failed: ") + status_.errorDetail
                          + " (" + std::to_string(rc) + ")").c_str());
        publish();
        return false;
    }
    positionTimer_.start();
    return true;
}

void MpvPlayer::setRenderContextReady(bool ready) {
    if (QThread::currentThread() != thread()) {
        QMetaObject::invokeMethod(this, [this, ready] { setRenderContextReady(ready); },
                                  Qt::QueuedConnection);
        return;
    }

    renderReady_ = ready;
    if (ready && pendingOpen_) {
        pendingOpen_ = false;
        const std::string url = pendingUrl_;
        pendingUrl_.clear();
        std::string error;
        loadFile(url, &error);
    }
}

void MpvPlayer::close() {
    if (!mpv_) return;
    positionTimer_.stop();
    pendingOpen_ = false;
    pendingUrl_.clear();
    if (initialized_) {
        const char* cmd[] = {"stop", nullptr};
        mpv_command(mpv_, cmd);
    }
    status_ = PlayerStatus{};
    status_.state = PlaybackState::Idle;
    status_.volume = pendingVolume_;
    status_.muted = pendingMuted_;
    status_.speed = pendingSpeed_;
    publish();
}

void MpvPlayer::setPaused(bool paused) {
    if (!initialized_) {
        pendingPaused_ = paused;
        return;
    }
    int flag = paused ? 1 : 0;
    mpv_set_property(mpv_, "pause", MPV_FORMAT_FLAG, &flag);
}

void MpvPlayer::stop() {
    positionTimer_.stop();
    pendingOpen_ = false;
    pendingUrl_.clear();
    if (initialized_) {
        const char* cmd[] = {"stop", nullptr};
        mpv_command(mpv_, cmd);
    }
    status_.state = PlaybackState::Idle;
    status_.positionMs = 0;
    publish();
}

void MpvPlayer::seekTo(int64_t ms) {
    if (!initialized_) {
        pendingSeekMs_ = ms;
        hasPendingSeek_ = true;
        return;
    }
    const double seconds = static_cast<double>(ms) / 1000.0;
    const std::string value = std::to_string(seconds);
    const char* cmd[] = {"seek", value.c_str(), "absolute", nullptr};
    mpv_command(mpv_, cmd);
}

void MpvPlayer::seekBy(int64_t deltaMs) {
    if (!initialized_) {
        pendingSeekMs_ = deltaMs;
        hasPendingSeek_ = true;
        return;
    }
    const double seconds = static_cast<double>(deltaMs) / 1000.0;
    const std::string value = std::to_string(seconds);
    const char* cmd[] = {"seek", value.c_str(), "relative", nullptr};
    mpv_command(mpv_, cmd);
}

void MpvPlayer::stepFrame(int direction) {
    if (!initialized_) return;
    const char* cmd[] = {direction >= 0 ? "frame-step" : "frame-back-step", nullptr};
    mpv_command(mpv_, cmd);
}

// 抓取当前显示帧（screenshot-raw），输出统一为 BGRA/BGRX。
// 用于进度条拖动时的缩略图；某些 VO/硬件解码组合不支持时返回空。
FrameImage MpvPlayer::grabFrame() {
    if (!mpv_ || !initialized_ || !grabFrameSupported_) return {};

    mpv_node result{};
    const char* args[] = {"screenshot-raw", nullptr};
    const int rc = mpv_command_ret(mpv_, args, &result);
    if (rc < 0) {
        grabFrameSupported_ = false;
        cpap::logMessage(cpap::LogLevel::Debug, "cpap",
                         (std::string("screenshot-raw unsupported: ") + mpv_error_string(rc)).c_str());
        return {};
    }

    FrameImage frame;
    std::string format;

    if (result.format == MPV_FORMAT_NODE_MAP) {
        const mpv_node_list* list = result.u.list;
        for (int i = 0; list && i < list->num; ++i) {
            const char* key = list->keys ? list->keys[i] : nullptr;
            if (!key) continue;
            const mpv_node& value = list->values[i];
            if (std::strcmp(key, "w") == 0 && value.format == MPV_FORMAT_INT64) {
                frame.width = static_cast<int>(value.u.int64);
            } else if (std::strcmp(key, "h") == 0 && value.format == MPV_FORMAT_INT64) {
                frame.height = static_cast<int>(value.u.int64);
            } else if (std::strcmp(key, "stride") == 0 && value.format == MPV_FORMAT_INT64) {
                frame.stride = static_cast<int>(value.u.int64);
            } else if (std::strcmp(key, "format") == 0 && value.format == MPV_FORMAT_STRING) {
                format = value.u.string ? value.u.string : "";
            } else if (std::strcmp(key, "data") == 0 && value.format == MPV_FORMAT_BYTE_ARRAY) {
                const mpv_byte_array* ba = value.u.ba;
                if (ba && ba->data && ba->size > 0) {
                    frame.data.assign(static_cast<const uint8_t*>(ba->data),
                                      static_cast<const uint8_t*>(ba->data) + ba->size);
                }
            }
        }
    }

    mpv_free_node_contents(&result);

    if (!frame.valid()) return {};
    if (frame.stride <= 0) frame.stride = frame.width * 4;

    // 统一成 BGRA（QImage::Format_RGB32 在小端下即为 B,G,R,A 字节序）
    const bool packed32 = (format == "bgr0" || format == "bgra"
                           || format == "rgb0" || format == "rgba");
    const bool packed24 = (format == "bgr24" || format == "rgb24");

    if (packed32) {
        const bool swapRedBlue = (format == "rgb0" || format == "rgba");
        if (swapRedBlue) {
            for (int y = 0; y < frame.height; ++y) {
                uint8_t* row = frame.data.data() + static_cast<size_t>(y) * frame.stride;
                for (int x = 0; x < frame.width; ++x) std::swap(row[x * 4], row[x * 4 + 2]);
            }
        }
        return frame;
    }

    if (packed24) {
        const bool swapRedBlue = (format == "rgb24");
        FrameImage out;
        out.width = frame.width;
        out.height = frame.height;
        out.stride = frame.width * 4;
        out.data.resize(static_cast<size_t>(out.stride) * out.height);
        for (int y = 0; y < frame.height; ++y) {
            const uint8_t* src = frame.data.data() + static_cast<size_t>(y) * frame.stride;
            uint8_t* dst = out.data.data() + static_cast<size_t>(y) * out.stride;
            for (int x = 0; x < frame.width; ++x) {
                const uint8_t b = swapRedBlue ? src[x * 3 + 2] : src[x * 3 + 0];
                const uint8_t g = src[x * 3 + 1];
                const uint8_t r = swapRedBlue ? src[x * 3 + 0] : src[x * 3 + 2];
                dst[x * 4 + 0] = b;
                dst[x * 4 + 1] = g;
                dst[x * 4 + 2] = r;
                dst[x * 4 + 3] = 255;
            }
        }
        return out;
    }

    grabFrameSupported_ = false;
    cpap::logMessage(cpap::LogLevel::Debug, "cpap",
                     ("screenshot-raw unsupported format: " + format).c_str());
    return {};
}

void MpvPlayer::setVolume(float volume) {
    const float v = clampVolume(volume);
    pendingVolume_ = v;
    status_.volume = v;
    if (!initialized_) return;
    double value = v;
    mpv_set_property(mpv_, "volume", MPV_FORMAT_DOUBLE, &value);
}

void MpvPlayer::setMuted(bool muted) {
    pendingMuted_ = muted;
    status_.muted = muted;
    if (!initialized_) return;
    int flag = muted ? 1 : 0;
    mpv_set_property(mpv_, "mute", MPV_FORMAT_FLAG, &flag);
}

void MpvPlayer::setSpeed(double speed) {
    const double s = clampSpeed(speed);
    pendingSpeed_ = s;
    status_.speed = s;
    if (!initialized_) return;
    double value = s;
    mpv_set_property(mpv_, "speed", MPV_FORMAT_DOUBLE, &value);
}

void MpvPlayer::selectAudioTrack(int id) {
    if (!initialized_) {
        pendingAudioTrack_ = id;
        return;
    }
    if (id == -2) {
        const char* cmd[] = {"cycle", "aid", nullptr};
        mpv_command(mpv_, cmd);
        return;
    }
    const std::string value = std::to_string(id);
    mpv_set_property_string(mpv_, "aid", value.c_str());
}

void MpvPlayer::selectSubtitleTrack(int id) {
    if (!initialized_) {
        pendingSubTrack_ = id;
        return;
    }
    if (id == -2) {
        const char* cmd[] = {"cycle", "sid", nullptr};
        mpv_command(mpv_, cmd);
        return;
    }
    const std::string value = std::to_string(id);
    mpv_set_property_string(mpv_, "sid", value.c_str());
}

void MpvPlayer::setSubtitleVisible(bool visible) {
    pendingSubVisible_ = visible;
    status_.subtitleVisible = visible;
    if (!initialized_) return;
    int flag = visible ? 1 : 0;
    mpv_set_property(mpv_, "sub-visibility", MPV_FORMAT_FLAG, &flag);
}

void MpvPlayer::setSubtitleFontSize(int points) {
    pendingSubFontSize_ = points > 0 ? points : 55;
    if (!initialized_) return;
    int64_t size = pendingSubFontSize_;
    mpv_set_property(mpv_, "sub-font-size", MPV_FORMAT_INT64, &size);
}

void MpvPlayer::setSubtitleOption(std::string_view name, std::string_view value) {
    if (name.empty()) return;

    // 语义名 → mpv 属性名（见 player_backend.h 的约定）。
    const std::string key(name);
    std::string prop;
    std::string val(value);
    if (key == "font-family") {
        prop = "sub-font";
    } else if (key == "font-size") {
        prop = "sub-font-size";
    } else if (key == "primary-color") {
        prop = "sub-color";
    } else if (key == "outline-color") {
        prop = "sub-border-color";
    } else if (key == "outline-width") {
        prop = "sub-border-size";
    } else if (key == "shadow") {
        prop = "sub-shadow-offset";
    } else if (key == "bold") {
        prop = "sub-bold";
        val = (val == "1" || val == "true") ? "yes" : "no";
    } else if (key == "italic") {
        prop = "sub-italic";
        val = (val == "1" || val == "true") ? "yes" : "no";
    } else if (key == "margin-v") {
        prop = "sub-margin-y";
    } else if (key == "alignment") {
        // 小键盘对齐 → mpv 的 sub-align-x + sub-pos
        const int align = std::atoi(val.c_str());
        const char* x = (align == 1 || align == 4 || align == 7) ? "left"
                        : (align == 3 || align == 6 || align == 9) ? "right"
                                                                   : "center";
        const char* pos = (align <= 3) ? "95" : (align >= 7) ? "5" : "50";
        pendingSubOptions_["sub-align-x"] = x;
        pendingSubOptions_["sub-pos"] = pos;
        if (!initialized_) return;
        mpv_set_property_string(mpv_, "sub-align-x", x);
        mpv_set_property_string(mpv_, "sub-pos", pos);
        return;
    } else {
        return;
    }

    pendingSubOptions_[prop] = val;
    if (!initialized_) return;
    if (mpv_set_property_string(mpv_, prop.c_str(), val.c_str()) < 0) {
        const char* cmd[] = {"set", prop.c_str(), val.c_str(), nullptr};
        mpv_command(mpv_, cmd);
    }
}

void MpvPlayer::setVideoOption(std::string_view name, std::string_view value) {
    if (!mpv_ || name.empty()) return;

    const std::string key(name);
    const std::string val(value);

    if (!initialized_) {
        mpv_set_option_string(mpv_, key.c_str(), val.c_str());
        return;
    }

    // 大多数视频滤镜选项在运行时是属性；失败则用 set 命令兜底
    if (mpv_set_property_string(mpv_, key.c_str(), val.c_str()) < 0) {
        const char* cmd[] = {"set", key.c_str(), val.c_str(), nullptr};
        mpv_command(mpv_, cmd);
    }
}

PlayerStatus MpvPlayer::status() const {
    return status_;
}

void MpvPlayer::setSurfaceSize(int width, int height) {
    if (!mpv_ || !initialized_ || width <= 0 || height <= 0) return;
    const std::string size = std::to_string(width) + "x" + std::to_string(height);
    const int rc = mpv_set_property_string(mpv_, "android-surface-size", size.c_str());
    if (rc < 0) {
        qWarning() << "[cpap] android-surface-size failed" << QString::fromStdString(size)
                   << mpv_error_string(rc);
    } else {
        qInfo() << "[cpap] android surface size" << QString::fromStdString(size);
    }
}

void MpvPlayer::processEvents() {
    if (!mpv_ || !initialized_) return;
    bool forceCold = false;
    while (true) {
        mpv_event* event = mpv_wait_event(mpv_, 0);
        if (!event || event->event_id == MPV_EVENT_NONE) break;

        switch (event->event_id) {
        case MPV_EVENT_START_FILE:
            status_.state = PlaybackState::Opening;
            status_.chapters.clear();
            forceCold = true;
            break;
        case MPV_EVENT_FILE_LOADED:
            forceCold = true;
            if (event->error < 0) {
                status_.state = PlaybackState::Error;
                status_.error = ErrorCode::UnsupportedFormat;
                status_.errorDetail = mpv_error_string(event->error);
                cpap::logMessage(cpap::LogLevel::Error, "mpv",
                                 (std::string("file-loaded error: ") + status_.errorDetail
                                  + " (" + std::to_string(event->error) + ")").c_str());
            } else {
                status_.state = PlaybackState::Playing;
                status_.error = ErrorCode::None;
                status_.errorDetail.clear();
                readChapters();
            }
            break;
        case MPV_EVENT_END_FILE: {
            forceCold = true;
            const auto* end = static_cast<mpv_event_end_file*>(event->data);
            if (end && end->reason == MPV_END_FILE_REASON_EOF) {
                status_.state = PlaybackState::Ended;
            } else if (end && end->reason == MPV_END_FILE_REASON_ERROR) {
                status_.state = PlaybackState::Error;
                status_.error = ErrorCode::UnsupportedFormat;
                status_.errorDetail = mpv_error_string(end->error);
                cpap::logMessage(cpap::LogLevel::Error, "mpv",
                                 (std::string("end-file error: ") + status_.errorDetail
                                  + " (" + std::to_string(end->error) + ")").c_str());
            }
            status_.chapters.clear();
            break;
        }
        case MPV_EVENT_LOG_MESSAGE: {
            const auto* msg = static_cast<mpv_event_log_message*>(event->data);
            if (msg) {
                std::string line = "[mpv/";
                line += msg->level ? msg->level : "?";
                line += "] ";
                line += msg->text ? msg->text : "";
                // 走 cpap 日志（发行版无控制台时会落到日志文件里）
                const char* level = msg->level ? msg->level : "";
                const bool isError = std::strstr(level, "error") || std::strstr(level, "fatal");
                const bool isWarn = std::strstr(level, "warn");
                cpap::logMessage(isError ? cpap::LogLevel::Error
                                        : (isWarn ? cpap::LogLevel::Warning : cpap::LogLevel::Debug),
                                 "mpv", line.c_str());
            }
            break;
        }
        default:
            break;
        }
    }
    publish(forceCold);
}

void MpvPlayer::logRuntimeStats() {
    if (!mpv_ || !initialized_) return;

    auto str = [this](const char* name) { return getString(mpv_, name); };
    auto dbl = [this](const char* name) {
        double value = 0.0;
        return getDouble(mpv_, name, &value) ? value : 0.0;
    };
    auto integer = [this](const char* name) {
        int64_t value = 0;
        return getInt(mpv_, name, &value) ? value : 0;
    };

    // 进程 CPU：% of one core（除以核数才是任务管理器里的百分比）
    double cpuOneCore = 0.0;
#ifdef _WIN32
    {
        static ULARGE_INTEGER lastKernel{};
        static ULARGE_INTEGER lastUser{};
        static DWORD lastTicks = 0;
        FILETIME createTime, exitTime, kernelTime, userTime;
        if (GetProcessTimes(GetCurrentProcess(), &createTime, &exitTime, &kernelTime, &userTime)) {
            ULARGE_INTEGER k, u;
            k.LowPart = kernelTime.dwLowDateTime;
            k.HighPart = kernelTime.dwHighDateTime;
            u.LowPart = userTime.dwLowDateTime;
            u.HighPart = userTime.dwHighDateTime;
            const DWORD now = GetTickCount();
            if (lastTicks != 0) {
                const double cpuSeconds =
                    static_cast<double>((k.QuadPart - lastKernel.QuadPart)
                                        + (u.QuadPart - lastUser.QuadPart)) / 1e7;
                const double wallSeconds = static_cast<double>(now - lastTicks) / 1000.0;
                if (wallSeconds > 0.0) cpuOneCore = cpuSeconds / wallSeconds * 100.0;
            }
            lastKernel = k;
            lastUser = u;
            lastTicks = now;
        }
    }
#endif

    const std::string hwdec = str("hwdec-current");
    const std::string vo = str("current-vo");
    const std::string gpuApi = str("gpu-api");
    const std::string gpuCtx = str("gpu-context");
    const std::string videoSync = str("video-sync");
    const std::string pixfmt = str("video-params/pixelformat");
    const std::string interp = str("interpolation");

    char line[512];
    std::snprintf(line, sizeof(line),
                  "hwdec=%s vo=%s api=%s/%s sync=%s interp=%s vfps=%.2f dfps=%.2f "
                  "drop=%d mistimed=%d decdrop=%d pix=%s %dx%d cpu=%.1f%%",
                  hwdec.empty() ? "(none)" : hwdec.c_str(),
                  vo.empty() ? "-" : vo.c_str(),
                  gpuApi.empty() ? "auto" : gpuApi.c_str(),
                  gpuCtx.empty() ? "auto" : gpuCtx.c_str(),
                  videoSync.empty() ? "-" : videoSync.c_str(),
                  interp.empty() ? "-" : interp.c_str(),
                  dbl("estimated-vf-fps"), dbl("display-fps"),
                  static_cast<int>(integer("drop-frame-count")),
                  static_cast<int>(integer("mistimed-frame-count")),
                  static_cast<int>(integer("decoder-frame-drop-count")),
                  pixfmt.empty() ? "-" : pixfmt.c_str(),
                  static_cast<int>(integer("video-params/w")),
                  static_cast<int>(integer("video-params/h")),
                  cpuOneCore);

    cpap::logMessage(cpap::LogLevel::Info, "stats", line);
}

void MpvPlayer::publish(bool forceCold) {    if (mpv_ && initialized_) {
        // 冷属性（编码/轨道/输出色彩等）每秒只读一次：10Hz 轮询里几十次
        // mpv_get_property 会不断抢占 mpv 内部锁，白白占用 GUI 线程。
        const bool cold = forceCold || (++coldTicks_ % 10) == 0;
        readProperties(cold);
    }
    if (sink_) sink_->onStatus(status_);
}

void MpvPlayer::readProperties(bool cold) {
    bool flag = false;
    double number = 0.0;
    int64_t integer = 0;

    // ---- 热属性：播放进度与状态，每个 tick 都要 ----
    if (getDouble(mpv_, "time-pos", &number)) {
        status_.positionMs = static_cast<int64_t>(number * 1000.0);
    }
    if (getFlag(mpv_, "pause", &flag)) {
        if (flag) {
            if (status_.state == PlaybackState::Playing) status_.state = PlaybackState::Paused;
        } else {
            if (status_.state == PlaybackState::Paused) status_.state = PlaybackState::Playing;
        }
    }
    if (getFlag(mpv_, "eof-reached", &flag) && flag) {
        status_.state = PlaybackState::Ended;
    }
    if (getFlag(mpv_, "mute", &flag)) status_.muted = flag;
    if (getDouble(mpv_, "volume", &number)) status_.volume = static_cast<float>(number);
    if (getDouble(mpv_, "speed", &number)) status_.speed = number;

    if (!cold) return;

    // ---- 冷属性：换文件 / 切轨 / 1Hz ----
    if (getDouble(mpv_, "duration", &number) && number > 0.0) {
        status_.durationMs = static_cast<int64_t>(number * 1000.0);
        status_.media.durationMs = status_.durationMs;
    }
    if (getInt(mpv_, "width", &integer)) status_.media.width = static_cast<int>(integer);
    if (getInt(mpv_, "height", &integer)) status_.media.height = static_cast<int>(integer);
    if (getDouble(mpv_, "container-fps", &number)) status_.media.fps = number;

    const std::string title = getString(mpv_, "media-title");
    if (!title.empty()) status_.media.title = title;

    const std::string hwdec = getString(mpv_, "hwdec-current");
    status_.hwdecActive = !hwdec.empty() && hwdec != "no";
    {
        static std::string lastHwdec;
        if (hwdec != lastHwdec) {
            lastHwdec = hwdec;
            cpap::logMessage(cpap::LogLevel::Info, "cpap",
                             ("hwdec: " + (hwdec.empty() ? std::string("(none)") : hwdec)).c_str());
        }
    }
    {
        static std::string lastVo;
        const std::string vo = getString(mpv_, "current-vo");
        if (!vo.empty() && vo != lastVo) {
            lastVo = vo;
            cpap::logMessage(cpap::LogLevel::Info, "cpap", ("vo: " + vo).c_str());
        }
    }

    const HdrKind source = detectHdr(mpv_);
    status_.media.sourceHdr = source;

    const std::string outGamma = getString(mpv_, "video-out-params/gamma");
    const std::string outPrimaries = getString(mpv_, "video-out-params/primaries");
    {
        static std::string lastKey;
        const std::string key = outGamma + "|" + outPrimaries;
        if (key != lastKey) {
            lastKey = key;
            cpap::logMessage(cpap::LogLevel::Debug, "cpap",
                             ("vo colorspace: " + key).c_str());
        }
    }

    const HdrKind output = detectOutputHdr(mpv_);
    if (output != HdrKind::Unknown) {
        status_.outputHdr = output;
    } else {
        bool hint = false;
        getFlag(mpv_, "target-colorspace-hint", &hint);
        status_.outputHdr = (hint && source != HdrKind::Sdr) ? HdrKind::Hdr10 : HdrKind::Sdr;
    }

    {
        int64_t ow = 0, oh = 0, oml = 0, omt = 0, omr = 0, omb = 0;
        const bool ok = getInt(mpv_, "osd-dimensions/w", &ow)
            && getInt(mpv_, "osd-dimensions/h", &oh)
            && getInt(mpv_, "osd-dimensions/ml", &oml)
            && getInt(mpv_, "osd-dimensions/mt", &omt)
            && getInt(mpv_, "osd-dimensions/mr", &omr)
            && getInt(mpv_, "osd-dimensions/mb", &omb);
        if (ok) {
            static QString last;
            const QString key = QStringLiteral("%1x%2 m%3/%4/%5/%6")
                .arg(ow).arg(oh).arg(oml).arg(omt).arg(omr).arg(omb);
            if (key != last) {
                last = key;
                cpap::logMessage(cpap::LogLevel::Debug, "cpap",
                                 ("osd dims: " + key.toStdString()).c_str());
            }
        }
    }

    const std::string vcodec = getString(mpv_, "video-codec-name");
    if (!vcodec.empty()) status_.media.videoCodec = vcodec;
    const std::string acodec = getString(mpv_, "audio-codec-name");
    if (!acodec.empty()) status_.media.audioCodec = acodec;

    status_.media.hasVideo = status_.media.width > 0 && status_.media.height > 0;
    if (getInt(mpv_, "audio-params/channel-count", &integer)) {
        status_.media.audioChannels = static_cast<int>(integer);
    }
    if (getInt(mpv_, "audio-params/sample-rate", &integer)) {
        status_.media.audioSampleRate = static_cast<int>(integer);
    }
    status_.media.hasAudio = status_.media.audioChannels > 0;

    status_.audioTrackId = static_cast<int>(parseTrackId(mpv_, "aid"));
    status_.subtitleTrackId = static_cast<int>(parseTrackId(mpv_, "sid"));
    if (getFlag(mpv_, "sub-visibility", &flag)) status_.subtitleVisible = flag;

    int64_t count = 0;
    int audioCount = 0;
    int subCount = 0;
    if (getInt(mpv_, "track-list/count", &count)) {
        for (int64_t i = 0; i < count; ++i) {
            const std::string type =
                getString(mpv_, ("track-list/" + std::to_string(i) + "/type").c_str());
            if (type == "audio") ++audioCount;
            else if (type == "sub") ++subCount;
        }
    }
    status_.audioTrackCount = audioCount;
    status_.subtitleTrackCount = subCount;
    status_.seekable = status_.durationMs > 0;
}

void MpvPlayer::readChapters() {
    status_.chapters.clear();
    if (!mpv_) return;

    int64_t count = 0;
    if (!getInt(mpv_, "chapter-list/count", &count) || count <= 0) return;

    status_.chapters.reserve(static_cast<size_t>(count));
    for (int64_t i = 0; i < count; ++i) {
        const std::string prefix = "chapter-list/" + std::to_string(i) + "/";
        Chapter chapter;
        chapter.title = getString(mpv_, (prefix + "title").c_str());
        double time = 0.0;
        if (getDouble(mpv_, (prefix + "time").c_str(), &time)) {
            chapter.timeMs = static_cast<int64_t>(time * 1000.0);
        }
        status_.chapters.push_back(std::move(chapter));
    }
    qInfo() << "[cpap] chapters" << status_.chapters.size();
}

} // namespace cpap
