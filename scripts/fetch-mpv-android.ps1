#requires -Version 7.0
<#
.SYNOPSIS
    获取 Android 版预编译 libmpv（来自 mpv-android 官方 release）。

.DESCRIPTION
    下载 mpv-android 的 x86_64/arm64 APK，解压出 libmpv.so 与 FFmpeg 依赖，
    并从对应 mpv 提交取 client.h/render.h/render_gl.h。
    产物位于 third_party/mpv/android（已被 .gitignore 忽略）。

    注意：mpv-android 使用较新的 NDK 构建，其 libc++_shared.so 必须随 APK 一起
    打包（scripts/build-android.ps1 会在 gradle 打包前替换部署目录里的版本）。

.EXAMPLE
    .\scripts\fetch-mpv-android.ps1 -Abi x86_64
#>
param(
    [ValidateSet("x86_64", "arm64_v8a")]
    [string]$Abi = "x86_64",
    [string]$MpvAndroidTag = "2026-09-17",
    [string]$MpvCommit = "0b7ed670f7c353dd3dd4f8ae0fc788a181a15aa6",
    [string]$RepoRoot = (Split-Path -Parent $PSScriptRoot),
    [string]$DownloadDir = "D:\Tools\Android\downloads\mpv-android"
)

$ErrorActionPreference = "Stop"
New-Item -ItemType Directory -Force -Path $DownloadDir | Out-Null

$destRoot = Join-Path $RepoRoot "third_party/mpv/android"
$destLib = Join-Path $destRoot "$Abi/lib"
$destInc = Join-Path $destRoot "include/mpv"
New-Item -ItemType Directory -Force -Path $destLib, $destInc | Out-Null

$apk = Join-Path $DownloadDir "mpv-$Abi.apk"
if (-not (Test-Path $apk) -or (Get-Item $apk).Length -lt 30MB) {
    $url = "https://github.com/mpv-android/mpv-android/releases/download/$MpvAndroidTag/app-default-$Abi-release.apk"
    Write-Host "==> 下载 $url"
    curl.exe -L --retry 10 --retry-all-errors -C - -s -S -o $apk $url
    if ($LASTEXITCODE -ne 0) { throw "下载失败" }
}

Write-Host "==> 解压 native 库"
Add-Type -AssemblyName System.IO.Compression.FileSystem
$zip = [IO.Compression.ZipFile]::OpenRead($apk)
try {
    foreach ($entry in $zip.Entries) {
        if ($entry.FullName -like "lib/$Abi/*.so" -and $entry.Name -ne "libplayer.so") {
            [IO.Compression.ZipFileExtensions]::ExtractToFile(
                $entry, (Join-Path $destLib $entry.Name), $true)
            Write-Host "    $($entry.Name)"
        }
    }
} finally {
    $zip.Dispose()
}

Write-Host "==> 下载 mpv 头文件"
$base = "https://raw.githubusercontent.com/mpv-player/mpv/$MpvCommit/include/mpv/"
foreach ($f in "client.h", "render.h", "render_gl.h") {
    curl.exe -L --retry 5 -s -S -o (Join-Path $destInc $f) ($base + $f)
    if ($LASTEXITCODE -ne 0) { throw "下载 $f 失败" }
}

if (-not (Test-Path (Join-Path $destLib "libmpv.so"))) {
    throw "libmpv.so 解压失败"
}
Write-Host "==> 完成: $destRoot" -ForegroundColor Green
