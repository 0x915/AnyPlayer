// SPDX-License-Identifier: LGPL-2.1-or-later
//
// Windows 平台的崩溃诊断 + 控制台编码适配。
//
// 放在平台层（src/platform/win32）而不是共享代码里：doc/00 C2 / doc/10 §9 要求
// 上层不得出现平台判断与原生系统头文件，所有平台能力都通过 cpap::Platform 暴露。
#include "win_platform.h"

#include "cpap/core/log.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <dbghelp.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <exception>
#include <iterator>
#include <string>

#pragma comment(lib, "dbghelp.lib")

namespace cpap {
namespace {

// ---------------------------------------------------------------- 控制台编码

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

/// UTF-8 → UTF-16 后按 Unicode 写控制台，绕开控制台代码页
/// （中文 Windows 是 936/GBK，直接写 UTF-8 会显示成「鑹插僵绌洪棿」这种乱码）。
/// 失败时退回「转成当前代码页再写」，最后才原样写 UTF-8。
void writeStderrUtf8(const char* utf8)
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

/// 注入给核心日志的写 stderr 实现：控制台按 Unicode，重定向按 UTF-8。
void logConsoleWriter(const char* utf8)
{
    if (stderrIsConsole()) {
        writeStderrUtf8(utf8);
        return;
    }
    std::fwrite(utf8, 1, std::strlen(utf8), stderr);
}

// ---------------------------------------------------------------- 崩溃诊断

const char* exceptionName(DWORD code)
{
    switch (code) {
    case EXCEPTION_ACCESS_VIOLATION: return "EXCEPTION_ACCESS_VIOLATION";
    case EXCEPTION_ARRAY_BOUNDS_EXCEEDED: return "EXCEPTION_ARRAY_BOUNDS_EXCEEDED";
    case EXCEPTION_BREAKPOINT: return "EXCEPTION_BREAKPOINT";
    case EXCEPTION_DATATYPE_MISALIGNMENT: return "EXCEPTION_DATATYPE_MISALIGNMENT";
    case EXCEPTION_FLT_DIVIDE_BY_ZERO: return "EXCEPTION_FLT_DIVIDE_BY_ZERO";
    case EXCEPTION_ILLEGAL_INSTRUCTION: return "EXCEPTION_ILLEGAL_INSTRUCTION";
    case EXCEPTION_IN_PAGE_ERROR: return "EXCEPTION_IN_PAGE_ERROR";
    case EXCEPTION_INT_DIVIDE_BY_ZERO: return "EXCEPTION_INT_DIVIDE_BY_ZERO";
    case EXCEPTION_INVALID_HANDLE: return "EXCEPTION_INVALID_HANDLE";
    case EXCEPTION_PRIV_INSTRUCTION: return "EXCEPTION_PRIV_INSTRUCTION";
    case EXCEPTION_STACK_OVERFLOW: return "EXCEPTION_STACK_OVERFLOW";
    default: return "UNKNOWN";
    }
}

/// 崩溃日志：%LOCALAPPDATA%\cpap\cpAnyPlayer\logs\crash-<时间戳>.txt
std::FILE* openCrashLog(char* pathOut, size_t pathSize)
{
    const char* local = std::getenv("LOCALAPPDATA");
    if (!local || !*local)
        return nullptr;
    char dir[MAX_PATH] = {};
    std::snprintf(dir, sizeof(dir), "%s\\cpap\\cpAnyPlayer\\logs", local);
    CreateDirectoryA(dir, nullptr);

    const std::time_t now = std::time(nullptr);
    std::tm localTm {};
    localtime_s(&localTm, &now);
    char stamp[32] = {};
    std::strftime(stamp, sizeof(stamp), "%Y%m%d-%H%M%S", &localTm);
    std::snprintf(pathOut, pathSize, "%s\\crash-%s.txt", dir, stamp);
    return std::fopen(pathOut, "w");
}

/// 崩溃时不能依赖 Qt/STL 的堆状态，全部用 FILE* + 固定缓冲。
/// 也刻意不走 log.cpp 的写入口：崩溃若发生在日志持锁期间会死锁。
void writeBoth(std::FILE* file, const char* text)
{
    writeStderrUtf8(text);
    std::fflush(stderr);
    if (file) {
        std::fputs(text, file);
        std::fflush(file);
    }
    OutputDebugStringA(text);
}

/// 用 DbgHelp 把调用栈解析成「模块!符号 + 偏移」。
void printStack(std::FILE* file, CONTEXT* context)
{
    const HANDLE process = GetCurrentProcess();
    const HANDLE thread = GetCurrentThread();

    SymSetOptions(SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS | SYMOPT_LOAD_LINES);
    const bool syms = SymInitialize(process, nullptr, TRUE) != FALSE;

    STACKFRAME64 frame = {};
    frame.AddrPC.Offset = context->Rip;
    frame.AddrPC.Mode = AddrModeFlat;
    frame.AddrFrame.Offset = context->Rbp;
    frame.AddrFrame.Mode = AddrModeFlat;
    frame.AddrStack.Offset = context->Rsp;
    frame.AddrStack.Mode = AddrModeFlat;

    char line[1024];
    for (int i = 0; i < 48; ++i) {
        if (!StackWalk64(IMAGE_FILE_MACHINE_AMD64, process, thread, &frame, context, nullptr,
                         SymFunctionTableAccess64, SymGetModuleBase64, nullptr))
            break;
        if (!frame.AddrPC.Offset)
            break;

        const DWORD64 addr = frame.AddrPC.Offset;
        char symbol[512] = {};
        const char* name = nullptr;
        DWORD64 displacement = 0;

        // DbgHelp 要求这块内存在调用期间有效。
        alignas(SYMBOL_INFO) unsigned char storage[sizeof(SYMBOL_INFO) + 512] = {};
        auto* info = reinterpret_cast<SYMBOL_INFO*>(storage);
        info->SizeOfStruct = sizeof(SYMBOL_INFO);
        info->MaxNameLen = 511;
        if (syms && SymFromAddr(process, addr, &displacement, info)) {
            std::snprintf(symbol, sizeof(symbol), "%s+0x%llx", info->Name,
                          static_cast<unsigned long long>(displacement));
            name = symbol;
        }

        IMAGEHLP_MODULE64 module = {};
        module.SizeOfStruct = sizeof(module);
        const char* moduleName = "?";
        if (syms && SymGetModuleInfo64(process, addr, &module))
            moduleName = module.ModuleName;

        if (name)
            std::snprintf(line, sizeof(line), "  #%02d 0x%016llx %s!%s\n", i,
                          static_cast<unsigned long long>(addr), moduleName, name);
        else
            std::snprintf(line, sizeof(line), "  #%02d 0x%016llx %s+0x%llx\n", i,
                          static_cast<unsigned long long>(addr), moduleName,
                          static_cast<unsigned long long>(addr - module.BaseOfImage));
        writeBoth(file, line);
    }

    if (syms)
        SymCleanup(process);
}

LONG WINAPI crashFilter(EXCEPTION_POINTERS* info)
{
    char path[MAX_PATH] = {};
    std::FILE* file = openCrashLog(path, sizeof(path));

    const DWORD code = info && info->ExceptionRecord ? info->ExceptionRecord->ExceptionCode : 0;
    const void* address = info && info->ExceptionRecord ? info->ExceptionRecord->ExceptionAddress
                                                        : nullptr;

    char line[1024];
    std::snprintf(line, sizeof(line),
                  "\n[cpap] ==== 崩溃 ====\n[cpap] 异常 0x%08lX (%s)\n[cpap] 地址 %p 线程 %lu\n",
                  static_cast<unsigned long>(code), exceptionName(code), address,
                  static_cast<unsigned long>(GetCurrentThreadId()));
    writeBoth(file, line);

    // 访问冲突的两个参数是「读/写」与目标地址，定位空指针/野指针很有用。
    if (info && info->ExceptionRecord && code == EXCEPTION_ACCESS_VIOLATION
        && info->ExceptionRecord->NumberParameters >= 2) {
        const ULONG_PTR mode = info->ExceptionRecord->ExceptionInformation[0];
        const ULONG_PTR target = info->ExceptionRecord->ExceptionInformation[1];
        std::snprintf(line, sizeof(line), "[cpap] 访问冲突：%s 0x%llx\n",
                      mode == 0 ? "读取" : (mode == 1 ? "写入" : "执行"),
                      static_cast<unsigned long long>(target));
        writeBoth(file, line);
    }

    if (info && info->ContextRecord) {
        writeBoth(file, "[cpap] 调用栈：\n");
        printStack(file, info->ContextRecord);
    }

    if (file) {
        std::snprintf(line, sizeof(line), "[cpap] 日志：%s\n", path);
        std::fclose(file);
    } else {
        std::snprintf(line, sizeof(line), "[cpap] （无法写日志文件）\n");
    }
    writeBoth(nullptr, line);
    std::fflush(stderr);

    // 直接退出：不弹「程序已停止工作」，也不触发 VS 实时调试器。
    return EXCEPTION_EXECUTE_HANDLER;
}

void onTerminate()
{
    char line[512];
    const char* what = "未知 C++ 异常";
    if (auto current = std::current_exception()) {
        try {
            std::rethrow_exception(current);
        } catch (const std::exception& e) {
            what = e.what();
        } catch (...) {
        }
    }
    std::snprintf(line, sizeof(line), "\n[cpap] ==== std::terminate ====\n[cpap] %s\n", what);
    writeBoth(nullptr, line);
    std::abort();
}

} // namespace

void WinPlatform::installCrashHandler()
{
    // 控制台中文显示：核心日志层保持平台无关，这里注入 Windows 的写法。
    logSetConsoleWriter(&logConsoleWriter);

    if (const char* dialog = std::getenv("CPAP_CRASH_DIALOG"); dialog && *dialog && *dialog != '0')
        return;   // 需要弹窗/调试器接管时保留系统默认行为

    // 1) 关掉 WER 与「实时调试」对话框（还有 CRT 的「中止/重试/忽略」）。
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
    _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
#if defined(_DEBUG)
    _CrtSetReportMode(_CRT_ASSERT, _CRTDBG_MODE_FILE);
    _CrtSetReportFile(_CRT_ASSERT, _CRTDBG_FILE_STDERR);
    _CrtSetReportMode(_CRT_ERROR, _CRTDBG_MODE_FILE);
    _CrtSetReportFile(_CRT_ERROR, _CRTDBG_FILE_STDERR);
#endif

    // 2) 未处理异常 → 打印到命令行 + 日志文件。
    SetUnhandledExceptionFilter(crashFilter);
    std::set_terminate(onTerminate);
}

} // namespace cpap
