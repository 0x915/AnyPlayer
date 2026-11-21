// SPDX-License-Identifier: LGPL-2.1-or-later
#include "cpap/backend/mpv/mpv_video_presenter.h"

#include "cpap/backend/mpv/mpv_player.h"
#include "cpap/backend/mpv/mpv_video_item.h"

namespace cpap {

QQuickItem* MpvVideoPresenter::createItem(QQuickItem* parent) {
    auto* item = new MpvVideoItem(parent);
    item->setSource(player_);
    return item;
}

void MpvVideoPresenter::attach(IPlayerBackend* backend) {
    player_ = dynamic_cast<MpvPlayer*>(backend);
}

} // namespace cpap
