#requires -Version 5.1
<#
cpAnyPlayer launcher.

Configures the environment variables needed when the deployed Qt runtime is not
next to the exe (or when the MSVC debug runtime is not on PATH), then starts
cpap_app.exe.

Usage:
  powershell -ExecutionPolicy Bypass -File scripts\run.ps1 [-Config auto|release|debug|sdl|null] [-Qt <path>] [-Vulkan] [-Console] [media/args...]

Examples:
  .\run.cmd
  .\run.cmd "D:\videos\movie.mkv"
  .\run-debug.cmd
  powershell -ExecutionPolicy Bypass -File scripts\run.ps1 -Config release -Vulkan
#>
[CmdletBinding()]
param(
    [ValidateSet('auto', 'dist', 'release', 'debug', 'sdl', 'null')]
    [string]$Config = 'auto',

    # Optional Qt root override, e.g. D:\Tools\Qt\6.8.3\msvc2022_64
    [string]$Qt = '',

    # Force the Vulkan render API for this session.
    [switch]$Vulkan,

    # Run in the current console (shows qDebug logs) instead of detaching.
    [switch]$Console,

    [Parameter(ValueFromRemainingArguments = $true)]
    [string[]]$AppArgs
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot

$buildDirs = [ordered]@{
    release = 'build-release'
    debug   = 'build'
    sdl     = 'build-sdl'
    null    = 'build-null'
}

function Get-BuildCandidates {
    $list = @()

    # 发行版目录（CMake 每次构建同步）；依赖已在旁边，无需 PATH 注入。
    $distDir = Join-Path $root 'bin'
    $distExe = Join-Path $distDir 'cpap_app.exe'
    if (Test-Path $distExe) {
        $list += [pscustomobject]@{
            Name = 'dist'
            Dir  = $distDir
            Exe  = $distExe
            Time = (Get-Item $distExe).LastWriteTime
        }
    }

    foreach ($name in $buildDirs.Keys) {
        $dir = Join-Path $root $buildDirs[$name]
        $exe = Join-Path $dir 'cpap_app.exe'
        if (Test-Path $exe) {
            $list += [pscustomobject]@{
                Name = $name
                Dir  = $dir
                Exe  = $exe
                Time = (Get-Item $exe).LastWriteTime
            }
        }
    }
    return $list
}

function Get-QtRoot {
    param([string]$ExeDir, [string]$Override)

    if ($Override) {
        $hasQt = (Test-Path (Join-Path $Override 'bin\Qt6Core.dll')) -or (Test-Path (Join-Path $Override 'bin\Qt6Cored.dll'))
        if ($hasQt) { return $Override }
        throw "Qt root not valid: $Override"
    }

    $cache = Join-Path $ExeDir 'CMakeCache.txt'
    if (Test-Path $cache) {
        $match = Select-String -Path $cache -Pattern '^CMAKE_PREFIX_PATH:.*=(.+)$' |
            Select-Object -First 1
        if ($match) {
            $first = ($match.Matches[0].Groups[1].Value -split ';')[0]
            $hasQt = (Test-Path (Join-Path $first 'bin\Qt6Core.dll')) -or (Test-Path (Join-Path $first 'bin\Qt6Cored.dll'))
            if ($hasQt) { return $first }
        }
    }

    $presets = Join-Path $root 'CMakePresets.json'
    if (Test-Path $presets) {
        try {
            $json = Get-Content $presets -Raw | ConvertFrom-Json
            foreach ($preset in $json.configurePresets) {
                $prefix = $preset.cacheVariables.CMAKE_PREFIX_PATH
                if ($prefix) {
                    $first = ($prefix -split ';')[0]
                    $hasQt = (Test-Path (Join-Path $first 'bin\Qt6Core.dll')) -or (Test-Path (Join-Path $first 'bin\Qt6Cored.dll'))
                    if ($hasQt) { return $first }
                }
            }
        } catch {
            # ignore malformed presets
        }
    }

    if ($env:QT_ROOT) { return $env:QT_ROOT }

    $fallback = 'D:\Tools\Qt\6.8.3\msvc2022_64'
    if (Test-Path (Join-Path $fallback 'bin\Qt6Core.dll')) { return $fallback }

    return $null
}

$candidates = Get-BuildCandidates
if ($candidates.Count -eq 0) {
    throw 'No cpap_app.exe found. Build first: cmake --preset debug; cmake --build --preset debug'
}

if ($Config -eq 'auto') {
    $pick = $candidates | Sort-Object Time -Descending | Select-Object -First 1
} else {
    $pick = $candidates | Where-Object { $_.Name -eq $Config } | Select-Object -First 1
}
if (-not $pick) {
    $names = ($candidates | ForEach-Object { $_.Name }) -join ', '
    throw "No $Config build found. Available: $names"
}

Write-Host 'cpAnyPlayer'
Write-Host "  exe : $($pick.Exe)"

$qtRoot = Get-QtRoot -ExeDir $pick.Dir -Override $Qt
$paths = @()

if ($qtRoot) {
    Write-Host "  qt  : $qtRoot"
    $qtBin = Join-Path $qtRoot 'bin'
    if (Test-Path $qtBin) { $paths += $qtBin }

    $qtQml = Join-Path $qtRoot 'qml'
    if (Test-Path $qtQml) {
        $env:QML2_IMPORT_PATH = $qtQml
        $env:QML_IMPORT_PATH = $qtQml
    }

    $qtPlugins = Join-Path $qtRoot 'plugins'
    if (Test-Path $qtPlugins) {
        $env:QT_PLUGIN_PATH = $qtPlugins
    }
} else {
    Write-Host '  qt  : (not found - relying on DLLs deployed next to the exe)'
}

# Native pipeline runtime (FFmpeg / libplacebo / libass) may live in third_party\deps.
foreach ($sub in @('third_party\deps\ffmpeg\bin', 'third_party\deps\libplacebo\bin',
                   'third_party\deps\subtitle\bin', 'third_party\deps\netshare\bin')) {
    $d = Join-Path $root $sub
    if (Test-Path $d) { $paths += $d }
}

# Platform plugin: prefer the deployed folder, then the Qt installation.
$deployedPlatforms = Join-Path $pick.Dir 'platforms'
if (Test-Path $deployedPlatforms) {
    $env:QT_QPA_PLATFORM_PLUGIN_PATH = $deployedPlatforms
} elseif ($qtRoot -and (Test-Path (Join-Path $qtRoot 'plugins\platforms'))) {
    $env:QT_QPA_PLATFORM_PLUGIN_PATH = Join-Path $qtRoot 'plugins\platforms'
}

# MSVC debug/release runtime, for machines where it is not in System32.
$vsWhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
if (Test-Path $vsWhere) {
    try {
        $vsPath = & $vsWhere -latest -property installationPath
        if ($vsPath) {
            $redist = Join-Path $vsPath 'VC\Redist\MSVC'
            if (Test-Path $redist) {
                $filter = if ($pick.Name -eq 'debug') { 'Microsoft.VC*.DebugCRT' } else { 'Microsoft.VC*.CRT' }
                $crt = Get-ChildItem -Path $redist -Recurse -Directory -Filter $filter -ErrorAction SilentlyContinue |
                    Select-Object -First 1
                if ($crt) { $paths += $crt.FullName }
            }
        }
    } catch {
        # ignore missing VS
    }
}

if ($paths.Count -gt 0) {
    $env:PATH = (($paths | Select-Object -Unique) -join ';') + ';' + $env:PATH
}

if ($Vulkan) {
    $env:CPAP_MPV_GPU = 'vulkan'
    Write-Host '  gpu : vulkan'
}

Set-Location $pick.Dir

if ($AppArgs.Count -gt 0) {
    Write-Host ("  args: " + ($AppArgs -join ' '))
}

if ($Console) {
    & $pick.Exe @AppArgs
    exit $LASTEXITCODE
}

$argLine = ''
if ($AppArgs.Count -gt 0) {
    $quoted = $AppArgs | ForEach-Object { '"' + ($_ -replace '"', '\"') + '"' }
    $argLine = $quoted -join ' '
}

if ($argLine.Length -gt 0) {
    Start-Process -FilePath $pick.Exe -WorkingDirectory $pick.Dir -ArgumentList $argLine | Out-Null
} else {
    Start-Process -FilePath $pick.Exe -WorkingDirectory $pick.Dir | Out-Null
}

Write-Host '  launched.'
