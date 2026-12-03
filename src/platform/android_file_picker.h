// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once

#include <QString>

#include <functional>

namespace cpap {

/// Android: 打开系统 SAF 文件选择器。
bool openAndroidFilePicker();

/// 选择完成后在 Qt 主线程回调 content:// URI。
void setAndroidFilePickedHandler(std::function<void(const QString&)> handler);

} // namespace cpap
