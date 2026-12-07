// SPDX-License-Identifier: LGPL-2.1-or-later
//
// Windows 的视频输出项：优先 GPU 零拷贝（D3D11 直通场景图），
// 零拷贝不可用时退化为回读。QML 只认 `VideoOutputItem`，看不到这一层。
#pragma once

#include "../video_output_item.h"

namespace cpap {

class D3d11VideoOutputItem : public VideoOutputItem {
    Q_OBJECT

public:
    explicit D3d11VideoOutputItem(QQuickItem* parent = nullptr) : VideoOutputItem(parent) {}

protected:
    QQuickItem* createOutputItemImpl(bool zeroCopy) override;
    void applyRenderScale(QQuickItem* item, qreal scale) override;
};

/// 注册 QML 类型 `Cpap.VideoOutputItem`（Windows 实现）。
void registerD3d11VideoOutputItem();

} // namespace cpap
