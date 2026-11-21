// SPDX-License-Identifier: LGPL-2.1-or-later
// 演示后端：无 libmpv 时也能启动、跑通交互与状态契约。
#pragma once

#include "cpap/core/player_backend.h"

#include <QElapsedTimer>
#include <QObject>
#include <QTimer>

#include <memory>

namespace cpap {

class NullPlayer : public QObject, public IPlayerBackend {
public:
    explicit NullPlayer(QObject* parent = nullptr);
    ~NullPlayer() override;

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
    PlayerStatus status() const override;

private:
    void tick();
    void publish();

    IStatusSink* sink_ = nullptr;
    PlayerStatus status_{};
    QTimer timer_;
    QElapsedTimer clock_;
    int64_t lastTickMs_ = 0;
    bool opened_ = false;
};

} // namespace cpap
