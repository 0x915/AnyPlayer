// SPDX-License-Identifier: LGPL-2.1-or-later
//
// 回读路径的 QML 类型（Android / Linux，以及 Windows 的退化路径）。
// 这里没有平台判断：只是把 VideoOutputItem 抽象接到 VideoTextureItem 上。
#pragma once

#include "../video_output_item.h"

namespace cpap {

/// 只走回读的实现（平台不支持 GPU 零拷贝时使用）。
class ReadbackVideoOutputItem : public VideoOutputItem {
    Q_OBJECT

public:
    explicit ReadbackVideoOutputItem(QQuickItem* parent = nullptr) : VideoOutputItem(parent) {}

protected:
    QQuickItem* createOutputItemImpl(bool /*zeroCopy*/) override {
        return createReadbackOutputItem(this, playerObject());
    }
};

/// 注册 QML 类型 `Cpap.VideoOutputItem`（回读实现）。
void registerReadbackVideoOutputItem();

} // namespace cpap
