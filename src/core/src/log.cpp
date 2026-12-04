// SPDX-License-Identifier: LGPL-2.1-or-later
#include "cpap/core/log.h"

#include <cstdio>
#include <mutex>

namespace cpap {

namespace {

FILE* g_file = nullptr;
std::mutex g_mutex;

} // namespace

bool logSetFile(const char* path) {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (g_file) {
        std::fclose(g_file);
        g_file = nullptr;
    }
    if (!path || !*path) return false;
    g_file = std::fopen(path, "w");
    return g_file != nullptr;
}

void logMessage(LogLevel level, const char* tag, const char* message) {
    const char* name = "DEBUG";
    switch (level) {
    case LogLevel::Debug:   name = "DEBUG"; break;
    case LogLevel::Info:    name = "INFO "; break;
    case LogLevel::Warning: name = "WARN "; break;
    case LogLevel::Error:   name = "ERROR"; break;
    }
    std::lock_guard<std::mutex> lock(g_mutex);
    std::fprintf(stderr, "[%s][%s] %s\n", name, tag ? tag : "-", message ? message : "");
    std::fflush(stderr);
    if (g_file) {
        static int debugLines = 0;
        std::fprintf(g_file, "[%s][%s] %s\n", name, tag ? tag : "-", message ? message : "");
        // Debug 日志可能很密集，攒够若干行再 flush，避免每条一次磁盘 I/O
        if (level != LogLevel::Debug || ++debugLines % 16 == 0) std::fflush(g_file);
    }
}

} // namespace cpap
