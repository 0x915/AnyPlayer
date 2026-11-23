// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once

#include <QString>

namespace cpap {

/// Android: 打开 content:// URI，返回 fd（失败 -1）。
int openAndroidContentFd(const QString& uri);

} // namespace cpap
