// SPDX-License-Identifier: LGPL-2.1-or-later
// libmpv 后端：效果面的实现之一（允许平台相关，业务层不可见）。
#pragma once

#include "cpap/core/player_backend.h"

#include <QObject>
#include <QTimer>

#include <memory>

struct mpv_handle;

namespace cpap {

class MpvPlayer : public QObject, public IPlayerBackend {
    Q_OBJECT
public:
    explicit MpvPlayer(QObject* parent = nullptr);
    ~MpvPlayer() override;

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
    PlayerStatus status() const override;

    /// 仅供 MpvVideoItem 的渲染上下文使用。
    mpv_handle* handle() const { return mpv_; }
    bool isReady() const { return mpv_ != nullptr; }

    /// 渲染上下文创建/销毁时由 MpvRenderer 通知；用于延迟 loadfile。
    void setRenderContextReady(bool ready);

signals:
    void wakeup();

private:
    bool loadFile(std::string_view url, std::string* error);
    void processEvents();
    void publish();
    void readProperties();

    mpv_handle* mpv_ = nullptr;
    IStatusSink* sink_ = nullptr;
    PlayerStatus status_{};
    bool pendingOpen_ = false;
    bool renderReady_ = false;
    std::string pendingUrl_;
    QTimer positionTimer_;
};

} // namespace cpap
