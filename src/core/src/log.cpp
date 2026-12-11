// SPDX-License-Identifier: LGPL-2.1-or-later
#include "cpap/core/log.h"

#include <cstdio>
#include <mutex>
#include <string>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace cpap {

namespace {

FILE* g_file = nullptr;
std::mutex g_mutex;

#if defined(_WIN32)
/// stderr 是不是真正的控制台（被重定向到文件/管道时为 false）。
bool stderrIsConsole()
{
    static const bool isConsole = [] {
        const HANDLE handle = GetStdHandle(STD_ERROR_HANDLE);
        DWORD mode = 0;
        return handle && handle != INVALID_HANDLE_VALUE && GetConsoleMode(handle, &mode) != 0;
    }();
    return isConsole;
}

/// 直接按 Unicode 写控制台：绕开控制台代码页（中文 Windows 是 936/GBK，
/// 直接 fwrite UTF-8 会显示成「鑹插僵绌洪棿」这种乱码）。
/// 失败时退回「转成当前控制台代码页再写」，最后才原样写 UTF-8。
void writeConsoleUtf8(const char* utf8)
{
    const int wideLen = MultiByteToWideChar(CP_UTF8, 0, utf8, -1, nullptr, 0);
    if (wideLen > 0) {
        std::wstring wide(size_t(wideLen), L'\0');
        MultiByteToWideChar(CP_UTF8, 0, utf8, -1, &wide[0], wideLen);
        const HANDLE handle = GetStdHandle(STD_ERROR_HANDLE);
        DWORD written = 0;
        if (WriteConsoleW(handle, wide.c_str(), DWORD(wideLen - 1), &written, nullptr)
            && written == DWORD(wideLen - 1))
            return;

        // 回退：转成控制台当前代码页（936 = GBK）再交给 CRT 写。
        const UINT cp = GetConsoleOutputCP();
        if (cp != 0 && cp != CP_UTF8) {
            const int ansiLen = WideCharToMultiByte(cp, 0, wide.c_str(), -1, nullptr, 0,
                                                    nullptr, nullptr);
            if (ansiLen > 1) {
                std::string ansi(size_t(ansiLen), '\0');
                WideCharToMultiByte(cp, 0, wide.c_str(), -1, &ansi[0], ansiLen, nullptr, nullptr);
                std::fwrite(ansi.data(), 1, ansi.size() - 1, stderr);
                return;
            }
        }
    }
    std::fputs(utf8, stderr);
}
#endif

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
    const std::string line = std::string("[") + name + "][" + (tag ? tag : "-") + "] "
                             + (message ? message : "") + "\n";
#if defined(_WIN32)
    if (stderrIsConsole())
        writeConsoleUtf8(line.c_str());
    else
        std::fwrite(line.data(), 1, line.size(), stderr);
#else
    std::fwrite(line.data(), 1, line.size(), stderr);
#endif
    std::fflush(stderr);
    if (g_file) {
        static int debugLines = 0;
        std::fwrite(line.data(), 1, line.size(), g_file);   // 日志文件始终 UTF-8
        // Debug 日志可能很密集，攒够若干行再 flush，避免每条一次磁盘 I/O
        if (level != LogLevel::Debug || ++debugLines % 16 == 0) std::fflush(g_file);
    }
}

} // namespace cpap

