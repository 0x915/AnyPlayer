// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once

#include "cpap/player/video_presenter.h"

namespace cpap {

class MpvPlayer;

class MpvVideoPresenter : public IVideoPresenter {
public:
    bool available() const override { return true; }
    QQuickItem* createItem(QQuickItem* parent) override;
    void attach(IPlayerBackend* backend) override;
    HdrKind outputHdrKind() const override { return HdrKind::Sdr; }

    MpvPlayer* player() const { return player_; }

private:
    MpvPlayer* player_ = nullptr;
};

} // namespace cpap
