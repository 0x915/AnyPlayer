// SPDX-License-Identifier: LGPL-2.1-or-later
// 平台能力探测（唯一允许出现平台分支的位置之一：src/platform）
#pragma once

#include <QUrl>

namespace cpap {

/// 桌面式窗口装饰：自绘标题栏、可拖动/缩放的无边框窗口。
/// Android 没有窗口外壳，返回 false。
bool hasDesktopWindowChrome();

/// 是否支持原生 HDR 视频窗口（Windows D3D11 + --wid）。
bool supportsNativeHdrWindow();

/// 把框架专有 URL（Android content://）解析为后端可读的路径。
/// 返回空表示无法访问；handle 非负时必须保持打开，播放结束/切换时调用
/// closePlayableHandle 释放。
QString resolvePlayableUrl(const QUrl& url, int* handle);

/// 释放 resolvePlayableUrl 返回的句柄。
void closePlayableHandle(int handle);

} // namespace cpap
