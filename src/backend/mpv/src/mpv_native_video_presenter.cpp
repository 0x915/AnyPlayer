// SPDX-License-Identifier: LGPL-2.1-or-later
#include "cpap/backend/mpv/mpv_native_video_presenter.h"

#include "cpap/backend/mpv/mpv_native_video_item.h"
#include "cpap/backend/mpv/mpv_player.h"

namespace cpap {

QQuickItem* MpvNativeVideoPresenter::createItem(QQuickItem* parent) {
    auto* item = new MpvNativeVideoItem(parent);
    item->setSource(player_);
    return item;
}

void MpvNativeVideoPresenter::attach(IPlayerBackend* backend) {
    player_ = dynamic_cast<MpvPlayer*>(backend);
}

} // namespace cpap
