// SPDX-License-Identifier: LGPL-2.1-or-later
// 视频呈现契约（Qt 层）。允许 Qt 类型，禁止平台类型。
#pragma once

#include "cpap/core/player_backend.h"

#include <QQuickItem>

namespace cpap {

class IVideoPresenter {
public:
    virtual ~IVideoPresenter() = default;

    /// 是否有可用的渲染实现。
    virtual bool available() const = 0;

    /// true 表示视频在原生子窗口中输出（HDR 直通），false 表示走 Qt FBO。
    virtual bool nativeWindow() const { return false; }

    /// 创建可嵌入 QML 的渲染项；由调用方设置 parent。
    /// 返回 nullptr 表示无渲染项（QML 显示占位画面）。
    virtual QQuickItem* createItem(QQuickItem* parent) = 0;

    /// 绑定播放后端，必须先于首帧。
    virtual void attach(IPlayerBackend* backend) = 0;

    /// v0.1 恒为 Sdr；HDR 直通在 v1.0 的 NativeWindowPresenter 中提供。
    virtual HdrKind outputHdrKind() const = 0;
};

} // namespace cpap
