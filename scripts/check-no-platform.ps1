#requires -Version 7.0
<#
.SYNOPSIS
    平台隔离检查（doc/00 C2、doc/10 §9、doc/12 ADR-011）。

    规则：上层代码（UI / 应用 / 播放器 / 输入 / 核心库 / 杂项工具）**不得**直接使用
    系统接口或其他平台依赖的接口；所有平台相关能力必须通过 `cpap::Platform`
    （src/platform）调用，每个平台在 src/platform/<os>/ 里实现。

    允许出现平台代码的目录（本脚本不扫描）：
      - src/platform/**            平台类实现（唯一入口）
      - src/backend/**             渲染/播放适配器
      - src/pipeline/platform/**   管线平台垫片
      - src/input/sdl3/**          SDL3 手柄适配器（跨平台第三方）

    检查项：
      A 平台判断（宏 / Qt.platform.os / QSysInfo）
      B 原生系统头文件（windows.h / dxgi / d3d11 / jni.h / unistd.h / android/ ...）
      C 操作系统专有环境变量（LOCALAPPDATA / APPDATA / SystemRoot ...）
      D 原生与 Qt 平台集成 API（QJniObject / QNativeInterface / winId / JavaVM /
        QStandardPaths / QStorageInfo —— 系统枚举一律走平台类）
      E QML 里的平台专有类型名（D3d11VideoItem / VideoTextureItem ...）
#>
$ErrorActionPreference = "Stop"
$repo = Split-Path -Parent $PSScriptRoot

$roots = @(
    "src\core",
    "src\app",
    "src\remote",
    "src\input",
    "src\player",
    "src\ui",
    "src\pipeline\include",
    "src\pipeline\ffmpeg",
    "src\pipeline\vulkan",
    "src\pipeline\subtitle"
)

# 平台适配器目录：允许直接使用系统接口
$excludeDirs = @(
    "src\platform\",
    "src\backend\",
    "src\pipeline\platform\",
    "src\input\sdl3\"
)

$whitelist = @(
    # 仅 __declspec(dllexport/dllimport)
    "src\core\include\cpap\core\export.h"
)

$rules = @(
    @{ id = "A 平台判断"
       pattern = '_WIN32|Q_OS_|QSysInfo|Qt\.platform\.os|__ANDROID__|__linux__|__APPLE__' },
    @{ id = "B 系统头文件"
       pattern = '#\s*include\s*[<"](windows|qt_windows|dwmapi|dxgi|d3d11|d3d12|dcomp|shellapi|shlobj|shobjidl|tlhelp32|psapi|powrprof|winsock|ws2tcpip|unistd|pthread|jni|android/|sys/|linux/)' },
    @{ id = "C 系统环境变量"
       pattern = 'LOCALAPPDATA|USERPROFILE|ProgramFiles|SystemRoot|HOMEDRIVE' },
    @{ id = "D 平台集成 API"
       pattern = 'QJniObject|QJniEnvironment|QNativeInterface|QWindowsWindow|QAndroidApplication|ANativeWindow|JavaVM|winId\s*\(|fromWinId|QStandardPaths|QStorageInfo' }
)

# QML 只允许使用平台中立的类型名
$qmlRule = @{ id = "E QML 平台专有类型"
              pattern = 'D3d11|D3D11|VideoTextureItem|QJniObject|ANativeWindow' }

$files = foreach ($root in $roots) {
    $full = Join-Path $repo $root
    if (Test-Path $full) {
        Get-ChildItem -Path $full -Recurse -File -Include *.cpp,*.h,*.hpp,*.qml,*.js
    }
}

$violations = @()
foreach ($file in $files) {
    $relative = [System.IO.Path]::GetRelativePath($repo, $file.FullName)
    if ($whitelist -contains $relative) { continue }

    $excluded = $false
    foreach ($dir in $excludeDirs) {
        if ($relative.StartsWith($dir)) { $excluded = $true; break }
    }
    if ($excluded) { continue }

    $isQml = $file.Extension -in @('.qml', '.js')
    $active = @($rules)
    if ($isQml) { $active += $qmlRule }

    foreach ($rule in $active) {
        $caseSensitive = $rule.id -notlike "E *"
        $hits = Select-String -Path $file.FullName -Pattern $rule.pattern -CaseSensitive:$caseSensitive -ErrorAction SilentlyContinue
        foreach ($hit in $hits) {
            $violations += "{0}:{1}: [{2}] {3}" -f $relative, $hit.LineNumber, $rule.id, $hit.Line.Trim()
        }
    }
}

if ($violations) {
    Write-Host "发现平台泄漏（违反 doc/00 C2：上层必须通过 cpap::Platform 调用）：" -ForegroundColor Red
    $violations | ForEach-Object { "  $_" }
    exit 1
}

Write-Host "平台隔离检查通过：0 命中" -ForegroundColor Green
exit 0
