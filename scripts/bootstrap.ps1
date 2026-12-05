#requires -Version 7.0
<#
.SYNOPSIS
    准备 cpAnyPlayer 的构建依赖：Qt 6.8.3 + NativePipeline 原生依赖。

.DESCRIPTION
    - Qt 不存在时，用 aqtinstall 安装到 -QtRoot。
    - 调用 fetch-native-deps.ps1 准备 FFmpeg + libplacebo(Vulkan)。
    - 调用 build-subtitle-deps.ps1 准备 libass 及其字体/整形依赖。
    - 不做全局安装，不修改系统环境变量。

.EXAMPLE
    .\scripts\bootstrap.ps1
#>
param(
    [string]$QtVersion = "6.8.3",
    [string]$QtRoot    = "D:\Tools\Qt",
    [string]$QtArch    = "win64_msvc2022_64",
    [switch]$WithSDL3
)

$ErrorActionPreference = "Stop"
$repo = Split-Path -Parent $PSScriptRoot

function Write-Step($text) { Write-Host "==> $text" -ForegroundColor Cyan }

# ---------- Qt ----------
$qtDir = Join-Path $QtRoot "$QtVersion\msvc2022_64"
if (Test-Path (Join-Path $qtDir "bin\Qt6Core.dll")) {
    Write-Step "Qt $QtVersion 已存在: $qtDir"
} else {
    Write-Step "安装 Qt $QtVersion（aqtinstall）"
    python -m pip install --quiet --upgrade aqtinstall
    python -m aqt install-qt windows desktop $QtVersion $QtArch `
        --archives qtbase qtdeclarative --base https://mirrors.aliyun.com/qt/ `
        -O $QtRoot --timeout 180
}

# ---------- NativePipeline 原生依赖（FFmpeg + libplacebo/Vulkan） ----------
Write-Step "准备 NativePipeline 原生依赖"
& (Join-Path $PSScriptRoot "fetch-native-deps.ps1")

# ---------- 字幕依赖（libass + freetype/harfbuzz/fribidi/libunibreak） ----------
Write-Step "准备字幕渲染依赖"
& (Join-Path $PSScriptRoot "build-subtitle-deps.ps1")

Write-Step "完成"
Write-Host "  Qt:  $qtDir"
Write-Host "  deps: $(Join-Path $repo 'third_party\deps')"

# ---------- SDL3（可选） ----------
if ($WithSDL3) {
    $sdlDir = Join-Path $repo "third_party\sdl3"
    if (Test-Path (Join-Path $sdlDir "include\SDL3\SDL.h")) {
        Write-Step "SDL3 已存在: $sdlDir"
    } else {
        Write-Step "下载 SDL3 prebuilt devel 包"
        $zip = Join-Path $repo "third_party\SDL3-devel.zip"
        curl.exe -L --retry 10 --retry-all-errors -C - -o $zip `
            "https://github.com/libsdl-org/SDL/releases/download/release-3.2.10/SDL3-devel-3.2.10-VC.zip"

        $tmp = Join-Path $repo "third_party\sdl3-extract"
        Remove-Item $tmp -Recurse -Force -ErrorAction SilentlyContinue
        Expand-Archive -Path $zip -DestinationPath $tmp -Force

        $entries = @(Get-ChildItem $tmp)
        if ($entries.Count -eq 1 -and $entries[0].PSIsContainer) {
            Move-Item $entries[0].FullName $sdlDir
        } else {
            Move-Item $tmp $sdlDir
        }
        Remove-Item $tmp -Recurse -Force -ErrorAction SilentlyContinue
    }
    Write-Host "  SDL3: $sdlDir"
}

Write-Host "下一步: .\scripts\build.ps1 -Config Debug"
