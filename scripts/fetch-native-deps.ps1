#requires -Version 7.0
<#
.SYNOPSIS
    下载并构建 NativePipeline（FFmpeg + libplacebo/Vulkan）的原生依赖。

.DESCRIPTION
    产物全部位于 third_party/deps（.gitignore 已排除），发行包只带运行库：

      ffmpeg/          FFmpeg 8.x LGPL shared（include + lib + bin/*.dll）
      libplacebo/      libplacebo 7.x 动态库（clang-cl 构建，内部静态链接 glslang）
      libplacebo-src/  构建目录（可删除，重建时自动还原）
      llvm/            仅当系统没有 clang-cl 时下载解包
      vulkan-sdk/      仅当系统没有安装 Vulkan SDK 时使用

    仓库不提供依赖源码：这里只记录版本与构建方式，CI/开发者执行本脚本即可得到同样的运行库。

.NOTES
    · libplacebo 上游只在 clang-cl / GCC 下验证过：cl.exe 缺少 __attribute__、
      __builtin_popcount 等扩展，因此固定用 clang-cl 构建（MSVC ABI，可直接链接）。
    · libplacebo 必须以 **动态库** 形式产出：Vulkan SDK 的 glslang 是 Release 静态库，
      若直接链进 Debug 程序会触发 LNK2038（RuntimeLibrary / _ITERATOR_DEBUG_LEVEL 不匹配）。
      封装进 libplacebo.dll 后，Debug/Release 都能用同一份运行库。
    · 解码不使用 Vulkan（见 doc/17 §6.1）：Vulkan 只做画面算法。
#>
param(
    [switch]$Force
)

$ErrorActionPreference = 'Stop'

$repo = Split-Path -Parent $PSScriptRoot
$deps = Join-Path $repo 'third_party\deps'
$dl = Join-Path $deps 'dl'
New-Item -ItemType Directory -Force -Path $deps, $dl | Out-Null

$ffmpegVersion = 'n8.1'
$libplaceboVersion = 'v7.387.0'
$llvmVersion = 'llvmorg-23.1.7'
$llvmMsiName = 'LLVM-23.1.7-win64.msi'
$vulkanHeadersVersion = 'v1.4.321'

function Write-Step([string]$text) {
    Write-Host ""
    Write-Host "=== $text ===" -ForegroundColor Cyan
}

function Get-Archive([string]$url, [string]$target) {
    if ((Test-Path $target) -and -not $Force) {
        Write-Host "已存在，跳过下载: $target"
        return
    }
    Write-Host "下载 $url"
    & curl.exe -L --fail --silent --show-error -o $target $url
    if ($LASTEXITCODE -ne 0) { throw "下载失败: $url" }
}

function Expand-Zip([string]$zip, [string]$dest) {
    if (Test-Path $dest) { Remove-Item $dest -Recurse -Force }
    New-Item -ItemType Directory -Force -Path $dest | Out-Null
    Expand-Archive -Force $zip -DestinationPath $dest
}

function Get-VsDevShell {
    $vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
    if (-not (Test-Path $vswhere)) { throw "找不到 vswhere.exe（需要 Visual Studio 2022+）" }
    $vsRoot = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    if (-not $vsRoot) { throw "找不到带 C++ 工具的 Visual Studio 安装" }
    return (Join-Path $vsRoot 'VC\Auxiliary\Build\vcvars64.bat')
}

function Get-VulkanSdk {
    if ($env:VULKAN_SDK -and (Test-Path (Join-Path $env:VULKAN_SDK 'Include\vulkan\vulkan_core.h'))) {
        return $env:VULKAN_SDK
    }
    $installed = Get-ChildItem 'C:\VulkanSDK' -Directory -ErrorAction SilentlyContinue |
        Sort-Object Name -Descending | Select-Object -First 1
    if ($installed) { return $installed.FullName }

    Write-Step "安装 Vulkan SDK（提供 Vulkan 头文件/导入库与 glslang）"
    $installer = Join-Path $dl 'vulkan-sdk.exe'
    Get-Archive 'https://sdk.lunarg.com/sdk/download/latest/windows/vulkan-sdk.exe' $installer
    Start-Process -FilePath $installer -ArgumentList '/S' -Wait
    $installed = Get-ChildItem 'C:\VulkanSDK' -Directory | Sort-Object Name -Descending | Select-Object -First 1
    if (-not $installed) { throw "Vulkan SDK 安装失败" }
    return $installed.FullName
}

function Get-ClangCl {
    $existing = Get-Command clang-cl.exe -ErrorAction SilentlyContinue
    if ($existing) { return $existing.Source }

    $llvmRoot = Join-Path $deps 'llvm'
    $found = Get-ChildItem $llvmRoot -Recurse -Filter 'clang-cl.exe' -ErrorAction SilentlyContinue |
        Select-Object -First 1
    if ($found) { return $found.FullName }

    Write-Step "解包 LLVM（libplacebo 需要 clang-cl）"
    $msi = Join-Path $dl 'llvm.msi'
    Get-Archive "https://github.com/llvm/llvm-project/releases/download/$llvmVersion/$llvmMsiName" $msi
    if (Test-Path $llvmRoot) { Remove-Item $llvmRoot -Recurse -Force }
    New-Item -ItemType Directory -Force -Path $llvmRoot | Out-Null
    # /a = 管理安装：只解包，不写注册表、不改 PATH。
    $p = Start-Process msiexec.exe -ArgumentList "/a `"$msi`" /qn TARGETDIR=`"$llvmRoot`"" -Wait -PassThru
    $found = Get-ChildItem $llvmRoot -Recurse -Filter 'clang-cl.exe' -ErrorAction SilentlyContinue |
        Select-Object -First 1
    if (-not $found) { throw "LLVM 解包失败（msiexec 退出码 $($p.ExitCode)）" }
    return $found.FullName
}

# ---------------------------------------------------------------- FFmpeg
Write-Step "FFmpeg $ffmpegVersion"
$ffmpegRoot = Join-Path $deps 'ffmpeg'
if (-not (Test-Path (Join-Path $ffmpegRoot 'include\libavcodec\avcodec.h')) -or $Force) {
    $zip = Join-Path $dl 'ffmpeg.zip'
    Get-Archive "https://github.com/FFmpeg-Builds/FFmpeg-Builds/releases/download/latest/ffmpeg-$ffmpegVersion-latest-win64-lgpl-shared-8.1.zip" $zip
    $tmp = Join-Path $dl 'ffmpeg_x'
    Expand-Zip $zip $tmp
    $inner = Get-ChildItem $tmp -Directory | Select-Object -First 1
    if (Test-Path $ffmpegRoot) { Remove-Item $ffmpegRoot -Recurse -Force }
    Move-Item $inner.FullName $ffmpegRoot
    Remove-Item $tmp -Recurse -Force
}
Write-Host "FFmpeg: $ffmpegRoot"

# ---------------------------------------------------------------- Vulkan SDK
$vulkanSdk = Get-VulkanSdk
Write-Host "Vulkan SDK: $vulkanSdk"

# ---------------------------------------------------------------- clang-cl
$clangCl = Get-ClangCl
Write-Host "clang-cl: $clangCl"
$clangDir = Split-Path -Parent $clangCl

# ---------------------------------------------------------------- libplacebo
Write-Step "libplacebo $libplaceboVersion"
$lplSrc = Join-Path $deps 'libplacebo-src'
$lplPrefix = Join-Path $deps 'libplacebo'

if (-not (Test-Path (Join-Path $lplSrc 'meson.build')) -or $Force) {
    $zip = Join-Path $dl 'libplacebo.zip'
    Get-Archive "https://github.com/haasn/libplacebo/archive/refs/tags/$libplaceboVersion.zip" $zip
    $tmp = Join-Path $dl 'lpl_x'
    Expand-Zip $zip $tmp
    $inner = Get-ChildItem $tmp -Directory | Select-Object -First 1
    if (Test-Path $lplSrc) { Remove-Item $lplSrc -Recurse -Force }
    Move-Item $inner.FullName $lplSrc
    Remove-Item $tmp -Recurse -Force
}

# libplacebo 需要 Vulkan 头（zip 不含 submodule），用官方 Vulkan-Headers 补齐。
$vkHeaders = Join-Path $lplSrc '3rdparty\Vulkan-Headers'
if (-not (Test-Path (Join-Path $vkHeaders 'include\vulkan\vulkan_core.h')) -or $Force) {
    $zip = Join-Path $dl 'vulkan-headers.zip'
    Get-Archive "https://github.com/KhronosGroup/Vulkan-Headers/archive/refs/tags/$vulkanHeadersVersion.zip" $zip
    $tmp = Join-Path $dl 'vk_x'
    Expand-Zip $zip $tmp
    $inner = Get-ChildItem $tmp -Directory | Select-Object -First 1
    if (Test-Path $vkHeaders) { Remove-Item $vkHeaders -Recurse -Force }
    Move-Item $inner.FullName $vkHeaders
    Remove-Item $tmp -Recurse -Force
}

# ---- 三处最小补丁（上游只验证 GCC/clang，MSVC 工具链下需要收敛） ----
$mesonBuild = Join-Path $lplSrc 'meson.build'
$mesonText = Get-Content $mesonBuild -Raw

if ($mesonText -match "-Wundef', '-Wshadow'") {
    $mesonText = $mesonText.Replace(@"
build_opts = [
  # Warnings
  '-Wundef', '-Wshadow', '-Wparentheses', '-Wpointer-arith',
  '-fno-math-errno', '-fno-signed-zeros', '-fno-trapping-math',
]
"@, "build_opts = []`n# 编译器未必支持 GCC 风格参数：逐个探测。")
    $mesonText = $mesonText.Replace("cc = meson.get_compiler('c')", @"
cc = meson.get_compiler('c')
foreach _opt : ['-Wundef', '-Wshadow', '-Wparentheses', '-Wpointer-arith', '-fno-math-errno', '-fno-signed-zeros', '-fno-trapping-math']
  if cc.has_argument(_opt)
    build_opts += _opt
  endif
endforeach
"@)
}

if ($mesonText -match "-Wmissing-prototypes") {
    $mesonText = $mesonText.Replace(@"
c_opts = [
  '-D_ISOC99_SOURCE', '-D_ISOC11_SOURCE', '-D_GNU_SOURCE', '-U__STRICT_ANSI__',
  '-Wmissing-prototypes',

  # Warnings to ignore
  '-Wno-sign-compare', '-Wno-unused-parameter',
  '-Wno-missing-field-initializers', '-Wno-type-limits',

  # Warnings to treat as errors
  '-Werror=implicit-function-declaration',
]
"@, @"
c_opts = [
  '-D_ISOC99_SOURCE', '-D_ISOC11_SOURCE', '-D_GNU_SOURCE', '-U__STRICT_ANSI__',
]

foreach _opt : [
  '-Wmissing-prototypes',
  '-Wno-sign-compare', '-Wno-unused-parameter',
  '-Wno-missing-field-initializers', '-Wno-type-limits',
  '-Werror=implicit-function-declaration',
]
  if cc.has_argument(_opt)
    c_opts += _opt
  endif
endforeach
"@)
}
Set-Content -Path $mesonBuild -Value $mesonText -Encoding utf8

# glslang：SDK 只提供静态库，且其子库不会被自动带上。
$glslMeson = Join-Path $lplSrc 'src\glsl\meson.build'
$glslText = Get-Content $glslMeson -Raw
$glslText = $glslText.Replace(
    "    glslang_deps += cxx.find_library('glslang', required: required, static: static)",
    "    glslang_deps += cxx.find_library('glslang', required: required, static: true, dirs: vulkan_lib_dirs)")
$glslText = $glslText.Replace(
    "    if static`n      glslang_deps += [`n        # Always required for static linking",
    "    # SDK 的 glslang 是静态库，即使 libplacebo 以 shared 构建也需要这些子库。`n    if true`n      glslang_deps += [`n")
Set-Content -Path $glslMeson -Value $glslText -Encoding utf8

# ---- 构建（clang-cl + meson） ----
$buildDir = Join-Path $lplSrc 'build'
if ((Test-Path (Join-Path $lplPrefix 'lib\libplacebo.lib')) -and -not $Force) {
    Write-Host "libplacebo 已构建，跳过（-Force 可重建）"
} else {
    $vcvars = Get-VsDevShell
    $cmdFile = Join-Path $dl 'build-libplacebo.cmd'
    $lines = @(
        '@echo off',
        "call `"$vcvars`" >nul",
        "set `"PATH=$clangDir;%PATH%`"",
        "set `"CC=clang-cl`"",
        "set `"CXX=clang-cl`"",
        "set `"INCLUDE=%INCLUDE%;$vulkanSdk\Include`"",
        "set `"LIB=%LIB%;$vulkanSdk\Lib`"",
        "cd /d `"$lplSrc`"",
        "if exist build rmdir /s /q build",
        "meson setup build --buildtype=release --default-library=shared --prefix=`"$lplPrefix`" " +
            "-Dvulkan=enabled -Dd3d11=disabled -Dopengl=disabled -Dshaderc=disabled -Dglslang=enabled " +
            "-Dvulkan-sdk=$vulkanSdk -Ddemos=false -Dtests=false -Dlcms=disabled -Dlibdovi=disabled " +
            "-Dxxhash=disabled -Dunwind=disabled || exit /b 1",
        "meson compile -C build || exit /b 1",
        "meson install -C build || exit /b 1"
    )
    Set-Content -Path $cmdFile -Value ($lines -join "`r`n") -Encoding ascii
    & $env:ComSpec /c $cmdFile
    if ($LASTEXITCODE -ne 0) { throw "libplacebo 构建失败（日志: $buildDir\meson-logs\meson-log.txt）" }
}

Write-Step "完成"
Write-Host "FFmpeg:      $ffmpegRoot"
Write-Host "Vulkan SDK:  $vulkanSdk"
Write-Host "libplacebo:  $lplPrefix"
