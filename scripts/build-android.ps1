#requires -Version 7.0
<#
.SYNOPSIS
    构建 Android APK（命令行，无需 Android Studio）。

.DESCRIPTION
    使用 bootstrap-android.ps1 安装的 JDK 17 / Android SDK / NDK / Gradle / Qt Android kit。
    默认构建 NullPlayer 版本（验证 UI / 输入 / IME / 生命周期）。

.PARAMETER Abi
    目标 ABI，需与设备一致：x86_64（常见 Android 虚拟机）或 arm64_v8a（真机）。

.PARAMETER Install
    构建完成后通过 adb 安装并启动（需要先 adb connect）。

.EXAMPLE
    .\scripts\build-android.ps1
    .\scripts\build-android.ps1 -Abi x86_64 -Install
#>
param(
    [ValidateSet("x86_64", "arm64_v8a")]
    [string]$Abi = "x86_64",
    [string]$AndroidRoot = "D:\Tools\Android",
    [string]$QtRoot = "D:\Tools\Qt",
    [string]$QtVersion = "6.8.3",
    [string]$NdkVersion = "26.1.10909125",
    [string]$BuildDir = "build-android",
    [switch]$Install,
    [switch]$Release,
    [switch]$Clean
)

$ErrorActionPreference = "Stop"
$repo = Split-Path -Parent $PSScriptRoot

$sdk       = Join-Path $AndroidRoot "sdk"
$jdk       = Join-Path $AndroidRoot "jdk17"
$gradle    = Join-Path $AndroidRoot "gradle-8.9"
$ndkRoot   = Join-Path $sdk "ndk\$NdkVersion"
$qtHost    = Join-Path $QtRoot "$QtVersion\msvc2022_64"
$qtAndroid = Join-Path $QtRoot "$QtVersion\android_$Abi"
$qtCmake   = Join-Path $qtAndroid "bin\qt-cmake.bat"

function Require($path, $hint) {
    if (-not (Test-Path $path)) {
        throw "缺少 $path`n请先运行: $hint"
    }
}

Require (Join-Path $jdk "bin\java.exe") ".\scripts\bootstrap-android.ps1 -Abi $Abi"
Require (Join-Path $sdk "platform-tools\adb.exe") ".\scripts\bootstrap-android.ps1 -Abi $Abi"
Require $ndkRoot ".\scripts\bootstrap-android.ps1 -Abi $Abi"
Require $qtCmake ".\scripts\bootstrap-android.ps1 -Abi $Abi"
Require (Join-Path $gradle "bin\gradle.bat") ".\scripts\bootstrap-android.ps1 -Abi $Abi"

$env:JAVA_HOME = $jdk
$env:ANDROID_SDK_ROOT = $sdk
$env:ANDROID_HOME = $sdk
$env:ANDROID_NDK_ROOT = $ndkRoot
$env:PATH = "$jdk\bin;$gradle\bin;$sdk\platform-tools;$env:PATH"

$buildPath = Join-Path $repo $BuildDir
if ($Clean -and (Test-Path $buildPath)) {
    Write-Host "==> 清理 $buildPath" -ForegroundColor Cyan
    Remove-Item $buildPath -Recurse -Force
}

Write-Host "==> 配置（ABI=$Abi）" -ForegroundColor Cyan
# 默认 Debug：APK 使用调试签名，可直接 adb install；Release 产物未签名。
$buildType = if ($Release) { "Release" } else { "Debug" }
# Qt/CMake 用 arm64-v8a；依赖目录用 arm64_v8a
$androidAbi = if ($Abi -eq "arm64_v8a") { "arm64-v8a" } else { $Abi }
& $qtCmake -S $repo -B $buildPath -G Ninja `
    "-DQT_HOST_PATH=$qtHost" `
    "-DANDROID_SDK_ROOT=$sdk" `
    "-DANDROID_NDK_ROOT=$ndkRoot" `
    "-DANDROID_ABI=$androidAbi" `
    "-DANDROID_PLATFORM=android-26" `
    "-DCPAP_WITH_MPV=ON" `
    "-DCPAP_BUILD_TESTS=OFF" `
    "-DCMAKE_BUILD_TYPE=$buildType"
if ($LASTEXITCODE -ne 0) { throw "配置失败" }

Write-Host "==> 构建 APK" -ForegroundColor Cyan
& cmake --build $buildPath --target apk
if ($LASTEXITCODE -ne 0) { throw "构建失败" }

# androiddeployqt 会用 NDK 自带的 libc++_shared.so 覆盖部署目录；
# 预编译 libmpv 由更新的 NDK 构建，依赖其中新增的符号，必须替换后再打包。
$mpvCxx = Join-Path $repo "third_party/mpv/android/$Abi/lib/libc++_shared.so"
$deployLibs = Join-Path $buildPath "src/android-build/libs/$Abi"
if ((Test-Path $mpvCxx) -and (Test-Path $deployLibs)) {
    Write-Host "==> 替换 libc++_shared.so（匹配 libmpv）" -ForegroundColor Cyan
    Copy-Item $mpvCxx (Join-Path $deployLibs "libc++_shared.so") -Force
    Push-Location (Join-Path $buildPath "src/android-build")
    try {
        & .\gradlew.bat assembleDebug
        if ($LASTEXITCODE -ne 0) { throw "Gradle 重新打包失败" }
    } finally {
        Pop-Location
    }
}

$apk = Get-ChildItem $buildPath -Recurse -Filter "*.apk" -ErrorAction SilentlyContinue |
    Sort-Object LastWriteTime -Descending |
    Select-Object -First 1
if (-not $apk) { throw "未找到 APK 输出" }

Write-Host ""
Write-Host "APK: $($apk.FullName)" -ForegroundColor Green
Write-Host ("大小: {0:N1} MB" -f ($apk.Length / 1MB))

if ($Install) {
    $device = & (Join-Path $sdk "platform-tools\adb.exe") devices |
        Select-String -Pattern "\sdevice$" |
        Select-Object -First 1
    if (-not $device) {
        throw "没有已连接的设备。先执行: adb connect <VM_IP>:<PORT>"
    }
    Write-Host "==> 安装到设备" -ForegroundColor Cyan
    & (Join-Path $sdk "platform-tools\adb.exe") install -r $apk.FullName
    if ($LASTEXITCODE -ne 0) { throw "adb install 失败" }
    & (Join-Path $sdk "platform-tools\adb.exe") shell am start -n "org.cpap.anyplayer/org.qtproject.qt.android.bindings.QtActivity"
    Write-Host "==> 查看日志: adb logcat -s cpap qt" -ForegroundColor Yellow
}
