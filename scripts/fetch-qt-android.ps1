#requires -Version 7.0
<#
.SYNOPSIS
    手动下载并解压 Qt Android kit（不依赖 aqt 的下载器）。

.DESCRIPTION
    aqt 的下载器在部分镜像/网络下会出现 checksum 错误；这里直接用 curl + 7zr，
    从镜像读取 Updates.xml，按包内 DownloadableArchives 下载并解压。

.EXAMPLE
    .\scripts\fetch-qt-android.ps1 -Abi x86_64
#>
param(
    [ValidateSet("x86_64", "arm64_v8a")]
    [string]$Abi = "x86_64",
    [string]$QtRoot = "D:\Tools\Qt",
    [string]$QtVersion = "6.8.3",
    [string]$Mirror = "https://mirrors.tuna.tsinghua.edu.cn/qt/",
    [string]$WorkDir = "D:\Tools\Android\downloads\qt-android"
)

$ErrorActionPreference = "Stop"

$dest = Join-Path $QtRoot "$QtVersion\android_$Abi"
if (Test-Path (Join-Path $dest "bin\qt-cmake.bat")) {
    Write-Host "已安装: $dest"
    exit 0
}

$qtNoDots = ($QtVersion -replace '\.', '')
$repo = "$($Mirror)online/qtsdkrepository/all_os/android/qt6_${qtNoDots}/qt6_${qtNoDots}_$Abi/"
$pkgName = "qt.qt6.$qtNoDots.android_$Abi"

New-Item -ItemType Directory -Force -Path $WorkDir, $dest | Out-Null

$xmlPath = Join-Path $WorkDir "Updates-$Abi.xml"
Write-Host "==> 读取 $repo"
curl.exe -L -s -S --retry 5 -o $xmlPath ($repo + "Updates.xml")
[xml]$xml = Get-Content $xmlPath -Raw
$pkg = $xml.Updates.PackageUpdate | Where-Object { $_.Name -eq $pkgName }
if (-not $pkg) { throw "找不到包 $pkgName" }

$prefix = $pkg.Version
$archives = $pkg.DownloadableArchives -split '\s*,\s*' | Where-Object { $_ }
Write-Host "==> Qt $prefix，$($archives.Count) 个归档"

$sevenZip = Join-Path $WorkDir "7zr.exe"
if (-not (Test-Path $sevenZip)) {
    Write-Host "==> 下载 7zr"
    curl.exe -L -s -S --retry 5 -o $sevenZip "https://www.7-zip.org/a/7zr.exe"
}

foreach ($a in $archives) {
    $file = Join-Path $WorkDir $a
    if (-not (Test-Path $file) -or (Get-Item $file).Length -lt 100000) {
        Write-Host "==> 下载 $a"
        curl.exe -L -s -S --retry 5 -o $file ($repo + $prefix + $a)
        # 部分镜像有索引但缺少归档（尤其 arm64）；回退到官方源
        if ((Get-Item $file -ErrorAction SilentlyContinue).Length -lt 100000) {
            $official = "https://download.qt.io/online/qtsdkrepository/all_os/android/qt6_${qtNoDots}/qt6_${qtNoDots}_$Abi/"
            Write-Host "==> 镜像不可用，改用官方源"
            curl.exe -L -s -S --retry 5 -o $file ($official + $prefix + $a)
        }
        if ((Get-Item $file).Length -lt 100000) { throw "下载失败: $a" }
    }
    Write-Host "==> 解压 $a"
    & $sevenZip x -y -o"$dest" $file | Out-Null
    if ($LASTEXITCODE -ne 0) { throw "解压失败: $a" }
}

if (-not (Test-Path (Join-Path $dest "bin\qt-cmake.bat"))) {
    throw "Qt Android kit 解压后缺少 bin\qt-cmake.bat"
}
Write-Host "==> 完成: $dest" -ForegroundColor Green
