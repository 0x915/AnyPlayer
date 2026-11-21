// SPDX-License-Identifier: LGPL-2.1-or-later
#include "cpap/core/log.h"

#include <cstdio>

namespace cpap {

void logMessage(LogLevel level, const char* tag, const char* message) {
    const char* name = "DEBUG";
    switch (level) {
    case LogLevel::Debug:   name = "DEBUG"; break;
    case LogLevel::Info:    name = "INFO "; break;
    case LogLevel::Warning: name = "WARN "; break;
    case LogLevel::Error:   name = "ERROR"; break;
    }
    std::fprintf(stderr, "[%s][%s] %s\n", name, tag ? tag : "-", message ? message : "");
    std::fflush(stderr);
}

} // namespace cpap
