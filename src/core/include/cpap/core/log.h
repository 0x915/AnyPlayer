// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once

#include <cstdio>

namespace cpap {

enum class LogLevel { Debug, Info, Warning, Error };

void logMessage(LogLevel level, const char* tag, const char* message);

/// 把日志同时写入文件（发行版没有控制台时用于排查问题）。
/// path 为空表示关闭文件输出。返回是否成功打开。
bool logSetFile(const char* path);

#define CPAP_LOG(level, tag, msg) ::cpap::logMessage(level, tag, msg)

} // namespace cpap
