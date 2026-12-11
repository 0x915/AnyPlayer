// SPDX-License-Identifier: LGPL-2.1-or-later
#include "app/crash_handler.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <exception>
#include <iterator>

#if defined(Q_OS_WIN) || defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <dbghelp.h>

#pragma comment(lib, "dbghelp.lib")
#endif

namespace cpap {
namespace {

/// 崩溃时不能依赖 Qt/STL 的堆状态，全部用 FILE* + 固定缓冲。
/// 注意：这里刻意不复用 log.cpp 的写法——如果崩溃发生在日志持锁期间，
/// 再走那把互斥量会死锁；所以这里直接自己转 UTF-16 写控制台。
void writeStderrUtf8(const char* text)
{
#if defined(_WIN32)
    const HANDLE handle = GetStdHandle(STD_ERROR_HANDLE);
    DWORD mode = 0;
    if (handle && handle != INVALID_HANDLE_VALUE && GetConsoleMode(handle, &mode)) {
        const int wideLen = MultiByteToWideChar(CP_UTF8, 0, text, -1, nullptr, 0);
        if (wideLen > 0) {
            wchar_t wide[2048];
            if (wideLen <= int(std::size(wide))) {
                MultiByteToWideChar(CP_UTF8, 0, text, -1, wide, wideLen);
                DWORD written = 0;
                WriteConsoleW(handle, wide, DWORD(wideLen - 1), &written, nullptr);
                return;
            }
        }
    }
#endif
    std::fputs(text, stderr);
}

void writeBoth(std::FILE* file, const char* text)
{
    writeStderrUtf8(text);
    std::fflush(stderr);
    if (file) {
        std::fputs(text, file);
        std::fflush(file);
    }
#if defined(_WIN32)
    OutputDebugStringA(text);
#endif
}

#if defined(_WIN32)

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
    std::tm local_tm {};
    localtime_s(&local_tm, &now);
    char stamp[32] = {};
    std::strftime(stamp, sizeof(stamp), "%Y%m%d-%H%M%S", &local_tm);
    std::snprintf(pathOut, pathSize, "%s\\crash-%s.txt", dir, stamp);
    return std::fopen(pathOut, "w");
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

#endif // _WIN32

} // namespace

void installCrashHandler()
{
#if defined(_WIN32)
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
#endif
}

} // namespace cpap
