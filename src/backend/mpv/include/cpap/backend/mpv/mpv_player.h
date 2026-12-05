// SPDX-License-Identifier: LGPL-2.1-or-later
// libmpv 后端：效果面的实现之一（允许平台相关，业务层不可见）。
//
// 初始化是延迟的：
//   - Windows 走原生窗口（--wid），由 MpvNativeVideoItem 提供 HWND 后初始化，
//     这样 mpv 可以自建 D3D11 交换链并输出 HDR；
//   - 其他平台走 libmpv render API，由渲染器请求初始化。
#pragma once

#include "cpap/core/player_backend.h"

#include <QObject>
#include <QTimer>

#include <map>
#include <memory>
#include <string>

struct mpv_handle;

namespace cpap {

class MpvPlayer : public QObject, public IPlayerBackend {
    Q_OBJECT
public:
    explicit MpvPlayer(QObject* parent = nullptr);
    ~MpvPlayer() override;

    void setStatusSink(IStatusSink* sink) override;

    /// 原生窗口模式：必须在 loadfile 之前调用。
    /// Windows：原生 HWND + D3D11/Vulkan（--wid）。
    void initializeNative(quintptr windowId);
    /// Android：SurfaceView 的 Surface + 原生 GPU 上下文（--wid）。
    bool initializeAndroidSurface(quintptr surfaceWid, int width, int height, bool vulkan);
    /// 渲染 API 模式（OpenGL FBO）。
    void initializeRenderApi();

    bool isInitialized() const { return initialized_; }
    bool isReady() const { return mpv_ != nullptr; }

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
    void setSurfaceSize(int width, int height) override;
    FrameImage grabFrame() override;
    PlayerStatus status() const override;

    /// 仅供 MpvRenderer 的渲染上下文使用。
    mpv_handle* handle() const { return mpv_; }
    void setRenderContextReady(bool ready);

signals:
    void wakeup();

private:
    bool finishInit(bool flushPending);
    bool loadFile(std::string_view url, std::string* error);
    void processEvents();
    void publish(bool forceCold = false);
    void readProperties(bool cold);
    void readChapters();
    /// 每 5 秒记录一次解码/渲染/CPU 状态，供用户回报问题时定位。
    void logRuntimeStats();

    mpv_handle* mpv_ = nullptr;
    IStatusSink* sink_ = nullptr;
    PlayerStatus status_{};

    bool initialized_ = false;
    bool nativeMode_ = false;
    bool pendingOpen_ = false;
    bool renderReady_ = false;
    std::string pendingUrl_;
    QTimer positionTimer_;
    QTimer statsTimer_;
    int coldTicks_ = 0;

    // 初始化前收到的命令
    bool pendingPaused_ = false;
    bool hasPendingSeek_ = false;
    int64_t pendingSeekMs_ = 0;
    float pendingVolume_ = 100.0f;
    bool pendingMuted_ = false;
    double pendingSpeed_ = 1.0;
    bool pendingSubVisible_ = true;
    int pendingSubFontSize_ = 55;
    /// 初始化前收到的字幕样式（属性名 → 值），初始化后统一 apply。
    std::map<std::string, std::string> pendingSubOptions_;
    int pendingAudioTrack_ = -1000;
    int pendingSubTrack_ = -1000;
    bool grabFrameSupported_ = true;
};

} // namespace cpap
