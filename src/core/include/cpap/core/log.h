// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once

#include <cstdio>

namespace cpap {

enum class LogLevel { Debug, Info, Warning, Error };

void logMessage(LogLevel level, const char* tag, const char* message);

/// 把日志同时写入文件（发行版没有控制台时用于排查问题）。
/// path 为空表示关闭文件输出。返回是否成功打开。
bool logSetFile(const char* path);

/// 替换「写 stderr」的实现（UTF-8 文本）。平台层用：Windows 控制台必须按
/// Unicode 写，否则中文会被按代码页（936）解码成乱码；其他平台默认直接写
/// UTF-8 就够了。传 nullptr 恢复默认实现。
/// 注意：回调会在日志互斥量内被调用，实现里不要再回调 logMessage()。
void logSetConsoleWriter(void (*writer)(const char* utf8));

#define CPAP_LOG(level, tag, msg) ::cpap::logMessage(level, tag, msg)

} // namespace cpap
