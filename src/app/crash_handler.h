// SPDX-License-Identifier: LGPL-2.1-or-later
//
// 崩溃诊断：把异常直接打到命令行（并写日志文件），而不是弹 Windows 的
// 「程序已停止工作」/ VS 实时调试器对话框。
//
// 只做诊断，不尝试恢复：打印完就让进程按原样退出（EXCEPTION_EXECUTE_HANDLER）。
#pragma once

namespace cpap {

/// 安装崩溃处理器（Windows 上同时关闭 WER/JIT 弹窗）。
/// CPAP_CRASH_DIALOG=1 可恢复系统默认行为（需要弹窗或让调试器接管时用）。
void installCrashHandler();

} // namespace cpap
