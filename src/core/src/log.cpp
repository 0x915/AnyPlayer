// SPDX-License-Identifier: LGPL-2.1-or-later
//
// 日志输出。核心层保持平台无关：
// 终端编码差异（Windows 控制台按代码页解码 UTF-8 → 中文乱码）由平台层通过
// logSetConsoleWriter() 注入，这里只负责拼行、落盘与默认的「直接写 UTF-8」。
#include "cpap/core/log.h"

#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>

namespace cpap {

namespace {

FILE* g_file = nullptr;
std::mutex g_mutex;
void (*g_consoleWriter)(const char* utf8) = nullptr;

void defaultConsoleWriter(const char* utf8)
{
    std::fwrite(utf8, 1, std::strlen(utf8), stderr);
}

} // namespace

void logSetConsoleWriter(void (*writer)(const char* utf8))
{
    std::lock_guard<std::mutex> lock(g_mutex);
    g_consoleWriter = writer;
}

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
    const std::string line = std::string("[") + name + "][" + (tag ? tag : "-") + "] "
                             + (message ? message : "") + "\n";
    if (g_consoleWriter)
        g_consoleWriter(line.c_str());
    else
        defaultConsoleWriter(line.c_str());
    std::fflush(stderr);
    if (g_file) {
        static int debugLines = 0;
        std::fwrite(line.data(), 1, line.size(), g_file);   // 日志文件始终 UTF-8
        // Debug 日志可能很密集，攒够若干行再 flush，避免每条一次磁盘 I/O
        if (level != LogLevel::Debug || ++debugLines % 16 == 0) std::fflush(g_file);
    }
}

} // namespace cpap
