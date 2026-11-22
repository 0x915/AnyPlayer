// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once

#include <QtGlobal>

namespace cpap {

/// Android SurfaceView → mpv `--wid`（jobject Surface 的全局引用指针）。
struct AndroidVideoSurface {
    quintptr wid = 0;   ///< NewGlobalRef(android.view.Surface)
    int width = 0;      ///< 像素
    int height = 0;
};

/// 在 Qt 内容之上创建全屏 SurfaceView，并等待 Surface 可用。
/// 仅用于原生视频平面的验证/落地；Qt QML 控件会被它覆盖。
AndroidVideoSurface createAndroidVideoSurface(int timeoutMs = 3000);

} // namespace cpap
