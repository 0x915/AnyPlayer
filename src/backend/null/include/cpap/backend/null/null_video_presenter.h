// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once

#include "cpap/player/video_presenter.h"

namespace cpap {

/// 无渲染能力的占位 Presenter：QML 回退到静态占位画面。
class NullVideoPresenter : public IVideoPresenter {
public:
    bool available() const override { return false; }
    QQuickItem* createItem(QQuickItem*) override { return nullptr; }
    void attach(IPlayerBackend*) override {}
    HdrKind outputHdrKind() const override { return HdrKind::Sdr; }
};

} // namespace cpap
