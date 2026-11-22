// SPDX-License-Identifier: LGPL-2.1-or-later
// 平台能力探测（唯一允许出现平台分支的位置之一：src/platform）
#pragma once

namespace cpap {

/// 桌面式窗口装饰：自绘标题栏、可拖动/缩放的无边框窗口。
/// Android 没有窗口外壳，返回 false。
bool hasDesktopWindowChrome();

/// 是否支持原生 HDR 视频窗口（Windows D3D11 + --wid）。
bool supportsNativeHdrWindow();

} // namespace cpap
