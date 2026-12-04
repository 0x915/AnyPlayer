#requires -Version 7.0
<#
.SYNOPSIS
    检查业务代码中是否出现了平台判断（doc/00 C2、doc/10 §9）。

    白名单：
      - src/core/include/cpap/core/export.h  （仅 __declspec）
      - src/app/main.cpp                     （入口初始化）

    backend / platform / input 适配器目录不扫描。
#>
$ErrorActionPreference = "Stop"
$repo = Split-Path -Parent $PSScriptRoot

$roots = @(
    "src\core",
    "src\input",
    "src\player",
    "src\ui",
    "src\pipeline\include",
    "src\pipeline\ffmpeg",
    "src\pipeline\vulkan"
)

$whitelist = @(
    "src\core\include\cpap\core\export.h",
    "src\app\main.cpp",
    # 契约头里只有「平台 → 垫片 → Vulkan 扩展」的说明表，不含代码分支。
    "src\pipeline\include\cpap\pipeline\frame_bridge.h"
)

$pattern = '_WIN32|Q_OS_|QSysInfo|Qt\.platform\.os|__ANDROID__|__linux__|__APPLE__'

$files = foreach ($root in $roots) {
    $full = Join-Path $repo $root
    if (Test-Path $full) {
        Get-ChildItem -Path $full -Recurse -File -Include *.cpp,*.h,*.hpp,*.qml,*.js
    }
}

$hits = foreach ($file in $files) {
    $relative = [System.IO.Path]::GetRelativePath($repo, $file.FullName)
    if ($whitelist -contains $relative) { continue }
    Select-String -Path $file.FullName -Pattern $pattern -ErrorAction SilentlyContinue
}

if ($hits) {
    Write-Host "发现平台判断（违反 doc/00 C2）：" -ForegroundColor Red
    $hits | ForEach-Object { "  {0}:{1}: {2}" -f $_.Path, $_.LineNumber, $_.Line.Trim() }
    exit 1
}

Write-Host "平台判断检查通过：0 命中" -ForegroundColor Green
exit 0
