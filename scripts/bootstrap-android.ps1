#requires -Version 7.0
<#
.SYNOPSIS
    安装 Android 命令行工具链（不需要 Android Studio）。

.DESCRIPTION
    - JDK 17（Temurin zip）
    - Android cmdline-tools + platform-tools + platform 35 + build-tools 35 + NDK
    - Gradle 8.9
    - Qt 6.8.3 Android kit（x86_64 或 arm64_v8a）
    全部解压到 -AndroidRoot / -QtRoot，不修改系统环境变量。

.EXAMPLE
    .\scripts\bootstrap-android.ps1 -Abi x86_64
    .\scripts\bootstrap-android.ps1 -Abi arm64_v8a
#>
param(
    [ValidateSet("x86_64", "arm64_v8a")]
    [string]$Abi = "x86_64",
    [string]$AndroidRoot = "D:\Tools\Android",
    [string]$QtRoot = "D:\Tools\Qt",
    [string]$QtVersion = "6.8.3",
    [string]$NdkVersion = "26.1.10909125"
)

$ErrorActionPreference = "Stop"
$repo = Split-Path -Parent $PSScriptRoot

$downloads = Join-Path $AndroidRoot "downloads"
$sdk       = Join-Path $AndroidRoot "sdk"
$jdk       = Join-Path $AndroidRoot "jdk17"
$gradle    = Join-Path $AndroidRoot "gradle-8.9"
$qtHost    = Join-Path $QtRoot "$QtVersion\msvc2022_64"
$qtAndroid = Join-Path $QtRoot "$QtVersion\android_$Abi"

New-Item -ItemType Directory -Force -Path $downloads, $sdk | Out-Null

function Write-Step($text) { Write-Host "==> $text" -ForegroundColor Cyan }

function Download($url, $file) {
    if (Test-Path $file) {
        Write-Step "已存在 $(Split-Path -Leaf $file)"
        return
    }
    Write-Step "下载 $(Split-Path -Leaf $file)"
    curl.exe -L --retry 10 --retry-all-errors -C - -o $file $url
    if ($LASTEXITCODE -ne 0) { throw "下载失败: $url" }
}

function Expand-Zip($zip, $dest) {
    Write-Step "解压 $(Split-Path -Leaf $zip)"
    New-Item -ItemType Directory -Force -Path $dest | Out-Null
    Expand-Archive -Path $zip -DestinationPath $dest -Force
}

# ---------- JDK ----------
if (-not (Test-Path (Join-Path $jdk "bin\javac.exe"))) {
    $zip = Join-Path $downloads "jdk17.zip"
    Download "https://api.adoptium.net/v3/binary/latest/17/ga/windows/x64/jdk/hotspot/normal/eclipse" $zip
    $tmp = Join-Path $AndroidRoot "jdk17-tmp"
    Remove-Item $tmp -Recurse -Force -ErrorAction SilentlyContinue
    Expand-Zip $zip $tmp
    $inner = Get-ChildItem $tmp -Directory | Select-Object -First 1
    if (-not $inner) { throw "JDK 解压目录为空" }
    Move-Item $inner.FullName $jdk
    Remove-Item $tmp -Recurse -Force -ErrorAction SilentlyContinue
}

# ---------- Android cmdline-tools ----------
$sdkManager = Join-Path $sdk "cmdline-tools\latest\bin\sdkmanager.bat"
if (-not (Test-Path $sdkManager)) {
    $zip = Join-Path $downloads "cmdline-tools.zip"
    Download "https://dl.google.com/android/repository/commandlinetools-win-11076708_latest.zip" $zip
    $tmp = Join-Path $AndroidRoot "cmdline-tools-tmp"
    Remove-Item $tmp -Recurse -Force -ErrorAction SilentlyContinue
    Expand-Zip $zip $tmp
    $tools = Join-Path $tmp "cmdline-tools"
    if (-not (Test-Path $tools)) { throw "cmdline-tools 解压结构异常" }
    New-Item -ItemType Directory -Force -Path (Join-Path $sdk "cmdline-tools") | Out-Null
    Move-Item $tools (Join-Path $sdk "cmdline-tools\latest")
    Remove-Item $tmp -Recurse -Force -ErrorAction SilentlyContinue
}

# ---------- 环境 ----------
$env:JAVA_HOME = $jdk
$env:ANDROID_SDK_ROOT = $sdk
$env:ANDROID_HOME = $sdk
$env:PATH = "$jdk\bin;$sdk\cmdline-tools\latest\bin;$sdk\platform-tools;$env:PATH"

# ---------- SDK 组件 ----------
Write-Step "接受 SDK 许可"
$yes = ("y`n" * 30)
$yes | & $sdkManager --sdk_root=$sdk --licenses | Out-Null

Write-Step "安装 platform-tools / platform 35 / build-tools 35 / NDK $NdkVersion"
& $sdkManager --sdk_root=$sdk `
    "platform-tools" `
    "platforms;android-35" `
    "build-tools;35.0.0" `
    "ndk;$NdkVersion"
if ($LASTEXITCODE -ne 0) { throw "sdkmanager 安装失败" }

# ---------- Gradle ----------
if (-not (Test-Path (Join-Path $gradle "bin\gradle.bat"))) {
    $zip = Join-Path $downloads "gradle-8.9-bin.zip"
    Download "https://services.gradle.org/distributions/gradle-8.9-bin.zip" $zip
    Expand-Zip $zip $AndroidRoot
}
$env:PATH = "$gradle\bin;$env:PATH"

# ---------- Qt Android kit ----------
if (-not (Test-Path (Join-Path $qtAndroid "bin\qt-cmake.bat"))) {
    Write-Step "安装 Qt $QtVersion android_$Abi"
    & (Join-Path $PSScriptRoot "fetch-qt-android.ps1") -Abi $Abi -QtRoot $QtRoot -QtVersion $QtVersion
}

# Gradle wrapper 默认从 services.gradle.org 下载（国内经常超时）；改到镜像并放宽超时
$wrapper = Join-Path $qtAndroid "src\3rdparty\gradle\gradle\wrapper\gradle-wrapper.properties"
if (Test-Path $wrapper) {
    $text = [IO.File]::ReadAllText($wrapper)
    $text = $text.Replace(
        'https\://services.gradle.org/distributions/gradle-8.10-bin.zip',
        'https\://mirrors.cloud.tencent.com/gradle/gradle-8.10-bin.zip')
    $text = $text.Replace('networkTimeout=10000', 'networkTimeout=60000')
    [IO.File]::WriteAllText($wrapper, $text)
}

# ---------- libmpv（预编译，含 libc++_shared） ----------
Write-Step "获取 Android libmpv"
& (Join-Path $PSScriptRoot "fetch-mpv-android.ps1") -Abi $Abi -RepoRoot $repo

# ---------- 结果 ----------
$ndkRoot = Join-Path $sdk "ndk\$NdkVersion"
Write-Step "完成"
Write-Host "  JDK:        $jdk"
Write-Host "  SDK:        $sdk"
Write-Host "  NDK:        $ndkRoot"
Write-Host "  Gradle:     $gradle"
Write-Host "  Qt host:    $qtHost"
Write-Host "  Qt Android: $qtAndroid"
Write-Host ""
Write-Host "构建命令（在当前 PowerShell 会话执行）：" -ForegroundColor Yellow
Write-Host @"
  `$env:JAVA_HOME = "$jdk"
  `$env:ANDROID_SDK_ROOT = "$sdk"
  `$env:ANDROID_NDK_ROOT = "$ndkRoot"
  `$env:PATH = "$jdk\bin;$gradle\bin;$sdk\platform-tools;`$env:PATH"
  & "$qtAndroid\bin\qt-cmake" -S . -B build-android -G Ninja ``
      -DQT_HOST_PATH="$qtHost" ``
      -DANDROID_SDK_ROOT="$sdk" ``
      -DANDROID_NDK_ROOT="$ndkRoot" ``
      -DCPAP_WITH_MPV=OFF -DCPAP_BUILD_TESTS=OFF
  cmake --build build-android --target apk
"@
Write-Host ""
Write-Host "设备连接（虚拟机）：adb connect <VM_IP>:<PORT>；然后 adb devices -l" -ForegroundColor Yellow
