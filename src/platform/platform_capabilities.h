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

/// 设置窗口形状：rounded=true 时用窗口区域（QRegion）把窗口裁成圆角，
/// 圆角外侧是真正被系统裁掉的透明区域（不是不透明填充）；false 则方角。
/// radiusLogical 是逻辑像素半径（全 UI 统一）。其他平台为空实现。
void applyWindowShape(QWindow* window, bool rounded, int radiusLogical);

/// 调整窗口大小时锁定画面宽高比（Windows：WM_SIZING 钩子；其他平台为空实现）。
/// extraWidth / extraHeight 是客户区里「不属于画面」的尺寸
/// （侧板栏宽度、标题栏 + 进度条 + 工具栏高度），用来反推画面区域。
void setWindowResizeAspect(QWindow* window, bool enabled, double aspect, int extraWidth,
                           int extraHeight);

/// 把网络共享 URL 规范成当前平台可用的路径。
/// Windows：smb://host/share/x → \\host\share\x（SMB 由系统重定向器处理，SMB1/2/3 都可用）；
/// 其他平台原样返回（由后续网络后端处理）。
QString normalizeNetworkPath(const QString& path);

/// 是否支持原生 HDR 视频窗口（Windows D3D11 + --wid）。
bool supportsNativeHdrWindow();

/// 显示器当前是否处于 HDR 模式（Windows: DXGI 查询；其他平台暂为 false）。
bool displayHdrActive();

/// 显示器 HDR 的 SDR 白点（nits），用于 HDR 合成时的参考亮度。
double displaySdrWhiteNits();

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
