// SPDX-License-Identifier: LGPL-2.1-or-later
#include "cpap/backend/mpv/mpv_video_presenter.h"

#include "cpap/backend/mpv/mpv_player.h"
#include "cpap/backend/mpv/mpv_video_item.h"

namespace cpap {

QQuickItem* MpvVideoPresenter::createItem(QQuickItem* parent) {
    // FBO 路径：先初始化 mpv（render API 模式），渲染上下文就绪后再 loadfile
    if (player_) player_->initializeRenderApi();
    auto* item = new MpvVideoItem(parent);
    item->setSource(player_);
    return item;
}

void MpvVideoPresenter::attach(IPlayerBackend* backend) {
    player_ = dynamic_cast<MpvPlayer*>(backend);
}

} // namespace cpap
