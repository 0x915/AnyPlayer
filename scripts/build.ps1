#requires -Version 7.0
<#
.SYNOPSIS
    配置、构建并测试 cpAnyPlayer（Windows / MSVC）。
.EXAMPLE
    .\scripts\build.ps1 -Config Debug
    .\scripts\build.ps1 -Config Release -WithTests:$false
#>
param(
    [ValidateSet("Debug", "Release", "RelWithDebInfo")]
    [string]$Config = "Debug",
    [string]$QtPath = "D:/Tools/Qt/6.8.3/msvc2022_64",
    [string]$BuildDir = "build",
    [bool]$WithTests = $true,
    [bool]$WithMpv = $true,
    [bool]$WithSDL3 = $false
)

$ErrorActionPreference = "Stop"
$repo = Split-Path -Parent $PSScriptRoot
Push-Location $repo
try {
    $vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
    $vsPath = & $vswhere -latest -property installationPath
    $vcvars = Join-Path $vsPath "VC\Auxiliary\Build\vcvars64.bat"
    if (-not (Test-Path $vcvars)) { throw "未找到 vcvars64.bat：$vcvars" }

    $tests = if ($WithTests) { "ON" } else { "OFF" }
    $mpv   = if ($WithMpv)   { "ON" } else { "OFF" }
    $sdl   = if ($WithSDL3)  { "ON" } else { "OFF" }

    Write-Host "==> configure" -ForegroundColor Cyan
    cmd /c "call `"$vcvars`" >nul 2>&1 && cmake -S . -B `"$BuildDir`" -G Ninja -DCMAKE_BUILD_TYPE=$Config -DCMAKE_PREFIX_PATH=`"$QtPath`" -DCPAP_BUILD_TESTS=$tests -DCPAP_WITH_MPV=$mpv -DCPAP_WITH_SDL3=$sdl"
    if ($LASTEXITCODE -ne 0) { throw "configure 失败" }

    Write-Host "==> build" -ForegroundColor Cyan
    cmd /c "call `"$vcvars`" >nul 2>&1 && cmake --build `"$BuildDir`" --parallel"
    if ($LASTEXITCODE -ne 0) { throw "构建失败" }

    if ($WithTests) {
        Write-Host "==> test" -ForegroundColor Cyan
        cmd /c "call `"$vcvars`" >nul 2>&1 && ctest --test-dir `"$BuildDir`" --output-on-failure"
        if ($LASTEXITCODE -ne 0) { throw "测试失败" }
    }

    Write-Host "==> 平台判断检查" -ForegroundColor Cyan
    & "$PSScriptRoot\check-no-platform.ps1"

    Write-Host "完成: $BuildDir\cpap_app.exe" -ForegroundColor Green
}
finally {
    Pop-Location
}
