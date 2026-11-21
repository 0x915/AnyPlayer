// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once

#include <cstdio>

namespace cpap {

enum class LogLevel { Debug, Info, Warning, Error };

void logMessage(LogLevel level, const char* tag, const char* message);

#define CPAP_LOG(level, tag, msg) ::cpap::logMessage(level, tag, msg)

} // namespace cpap
