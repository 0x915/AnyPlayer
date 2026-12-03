// SPDX-License-Identifier: LGPL-2.1-or-later
// 平台能力探测（唯一允许出现平台分支的位置之一：src/platform）
#pragma once

#include <QUrl>

#include <functional>

class QWindow;

namespace cpap {

/// 桌面式窗口装饰：自绘标题栏、可拖动/缩放的无边框窗口。
/// Android 没有窗口外壳，返回 false。
bool hasDesktopWindowChrome();

/// 为无边框窗口套上系统风格的细边框（Windows 11：圆角 + 深色边框）。
/// 与系统对话框的边框一致；其他平台为空实现。
void applyNativeWindowFrame(QWindow* window);

/// 是否支持原生 HDR 视频窗口（Windows D3D11 + --wid）。
bool supportsNativeHdrWindow();

/// 把框架专有 URL（Android content://）解析为后端可读的路径。
/// 返回空表示无法访问；handle 非负时必须保持打开，播放结束/切换时调用
/// closePlayableHandle 释放。
QString resolvePlayableUrl(const QUrl& url, int* handle);

/// 释放 resolvePlayableUrl 返回的句柄。
void closePlayableHandle(int handle);

/// 打开系统文件选择器；返回 true 表示由平台接管（Android SAF）。
bool openSystemFilePicker();

/// 平台文件选择结果（content:// 等）回调。
void setSystemFilePickedHandler(std::function<void(const QString&)> handler);

} // namespace cpap
