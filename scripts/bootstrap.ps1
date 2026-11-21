#requires -Version 7.0
<#
.SYNOPSIS
    准备 cpAnyPlayer 的构建依赖：Qt 6.8.3 + libmpv dev。

.DESCRIPTION
    - Qt 不存在时，用 aqtinstall 安装到 -QtRoot。
    - libmpv 不存在时，从 shinchiro/mpv-winbuild-cmake 下载 mpv-dev 包，
      并用 MSVC 的 dumpbin/lib 生成导入库。
    - 不做全局安装，不修改系统环境变量。

.EXAMPLE
    .\scripts\bootstrap.ps1
#>
param(
    [string]$QtVersion = "6.8.3",
    [string]$QtRoot    = "D:\Tools\Qt",
    [string]$QtArch    = "win64_msvc2022_64",
    [string]$MpvTag    = "20261111",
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

# ---------- libmpv ----------
$mpvDir = Join-Path $repo "third_party\mpv"
$dll = Join-Path $mpvDir "libmpv-2.dll"
$lib = Join-Path $mpvDir "mpv-2.lib"

if ((Test-Path $dll) -and (Test-Path $lib)) {
    Write-Step "libmpv 已存在: $mpvDir"
} else {
    New-Item -ItemType Directory -Force -Path $mpvDir | Out-Null

    if (-not (Test-Path $dll)) {
        Write-Step "查询 mpv-dev 发布地址"
        $headers = @{ "User-Agent" = "cpAnyPlayer-bootstrap" }
        $release = Invoke-RestMethod `
            -Uri "https://api.github.com/repos/shinchiro/mpv-winbuild-cmake/releases/tags/$MpvTag" `
            -Headers $headers -TimeoutSec 60

        $asset = $release.assets | Where-Object { $_.name -like "mpv-dev-x86_64-*.7z" } |
                 Select-Object -First 1
        if (-not $asset) { throw "找不到 mpv-dev-x86_64 资产（tag=$MpvTag）" }

        $archive = Join-Path $repo "third_party\mpv.7z"
        Write-Step "下载 $($asset.name)（支持断点续传）"
        curl.exe -L --retry 10 --retry-all-errors -C - -o $archive $asset.browser_download_url

        Write-Step "解压"
        & "$env:SystemRoot\System32\tar.exe" -xf $archive -C $mpvDir
        if ($LASTEXITCODE -ne 0) { throw "解压失败" }
    }

    if (-not (Test-Path $lib)) {
        Write-Step "生成 MSVC 导入库 mpv-2.lib"
        $vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
        $vsPath = & $vswhere -latest -property installationPath
        $vcvars = Join-Path $vsPath "VC\Auxiliary\Build\vcvars64.bat"

        $exportsTxt = Join-Path $mpvDir "exports.txt"
        cmd /c "call `"$vcvars`" >nul 2>&1 && dumpbin /exports `"$dll`" > `"$exportsTxt`""
        $names = Get-Content $exportsTxt | ForEach-Object {
            if ($_ -match '^\s+\d+\s+[0-9A-Fa-f]+\s+[0-9A-Fa-f]+\s+(\S+)$') { $Matches[1] }
        } | Where-Object { $_ -notmatch '^\[NONAME\]' }

        $def = @("LIBRARY libmpv-2.dll", "EXPORTS") + ($names | ForEach-Object { "  $_" })
        $defPath = Join-Path $mpvDir "mpv.def"
        Set-Content -Path $defPath -Value $def -Encoding ASCII

        cmd /c "call `"$vcvars`" >nul 2>&1 && lib /def:`"$defPath`" /machine:x64 /out:`"$lib`""
        if ($LASTEXITCODE -ne 0) { throw "导入库生成失败" }
    }
}

Write-Step "完成"
Write-Host "  Qt:  $qtDir"
Write-Host "  mpv: $mpvDir"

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
