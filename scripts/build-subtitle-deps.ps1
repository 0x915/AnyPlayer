#requires -Version 7.0
<#
.SYNOPSIS
    下载并构建字幕渲染依赖（libass + freetype + harfbuzz + fribidi）。

.DESCRIPTION
    产物全部位于 third_party/deps/subtitle（.gitignore 已排除），发行包只带运行库：

      include/   头文件（ass.h / ft2build.h / hb.h / fribidi.h）
      lib/       .lib 导入库 + pkgconfig/*.pc
      bin/       *.dll 运行库（随发行包一起分发）

    为什么全部构建成 DLL：
      · harfbuzz 是 C++，静态库会把 Release 的 _ITERATOR_DEBUG_LEVEL 带进 Debug 程序，
        触发 LNK2038；DLL 边界各自持有 CRT，Debug/Release 共用同一份运行库。
      · freetype / fribidi 是 FTL / LGPL，DLL 形态也最省心（可替换）。

    许可：libass(ISC) / freetype(FTL 或 GPLv2，选 FTL) / harfbuzz(MIT) / fribidi(LGPL-2.1+)
    / libunibreak(MIT，静态链进 ass-9.dll，不额外占运行库)
    全部允许只分发运行库；仓库不提供依赖源码，本脚本记录版本与构建方式。

.NOTES
    · meson 需要 MSVC 环境：这里用 vcvars64.bat 起 cmd，并把 D:\Tools\shared\bin
      从 PATH 里摘掉（那里有 GNU 的 link.exe，会被 meson 当成 MSVC 链接器）。
    · libass 关掉 fontconfig（Windows 上没有），开 DirectWrite 以枚举系统字体；
      Android/Linux 的系统字体由我们自己的垫片注册（src/pipeline/platform/*/system_fonts.cpp）。
#>
param(
    [switch]$Force
)

$ErrorActionPreference = 'Stop'

$repo = Split-Path -Parent $PSScriptRoot
$deps = Join-Path $repo 'third_party\deps'
$root = Join-Path $deps 'subtitle'
$dl = Join-Path $deps 'dl'
$src = Join-Path $root '_src'
$build = Join-Path $root '_build'
New-Item -ItemType Directory -Force -Path $deps, $dl, $root, $src, $build | Out-Null
if ($Force) { Remove-Item (Join-Path $build '*') -Recurse -Force -ErrorAction Ignore }

$sources = @(
    @{ Name = 'fribidi-1.0.16';  Url = 'https://github.com/fribidi/fribidi/releases/download/v1.0.16/fribidi-1.0.16.tar.xz'; Dir = 'fribidi-1.0.16' },
    @{ Name = 'freetype-2.13.3'; Url = 'https://github.com/freetype/freetype/archive/refs/tags/VER-2-13-3.tar.gz'; Dir = 'freetype-VER-2-13-3' },
    @{ Name = 'harfbuzz-10.1.0'; Url = 'https://github.com/harfbuzz/harfbuzz/releases/download/10.1.0/harfbuzz-10.1.0.tar.xz'; Dir = 'harfbuzz-10.1.0' },
    @{ Name = 'libunibreak-6.1'; Url = 'https://github.com/adah1972/libunibreak/releases/download/libunibreak_6_1/libunibreak-6.1.tar.gz'; Dir = 'libunibreak-6.1' },
    @{ Name = 'libass-0.17.3';   Url = 'https://github.com/libass/libass/releases/download/0.17.3/libass-0.17.3.tar.xz'; Dir = 'libass-0.17.3' }
)

foreach ($s in $sources) {
    $archive = Join-Path $dl ($s.Name + [System.IO.Path]::GetExtension($s.Url))
    if (-not (Test-Path $archive)) {
        Write-Host "下载 $($s.Name)"
        curl.exe -sL --fail -o $archive $s.Url
        if ($LASTEXITCODE -ne 0) { throw "下载失败: $($s.Url)" }
    }
    if (-not (Test-Path (Join-Path $src $s.Dir))) {
        Write-Host "解包 $($s.Name)"
        & 'C:\Windows\System32\tar.exe' -xf $archive -C $src
        if ($LASTEXITCODE -ne 0) { throw "解包失败: $archive" }
    }
}

# meson 需要一个不包含 GNU link.exe 的 PATH，并且要能找到 ninja。
$toolDir = Join-Path $env:TEMP 'cpap-meson-tools'
New-Item -ItemType Directory -Force -Path $toolDir | Out-Null
$ninja = (Get-Command ninja -ErrorAction SilentlyContinue).Source
if (-not $ninja) { throw '未找到 ninja（meson 后端）' }
Copy-Item $ninja $toolDir -Force
$cleanPath = (($env:PATH -split ';' | Where-Object { $_ -and ($_ -notmatch 'Tools\\shared\\bin') }) -join ';')

$vcvars = Get-ChildItem 'C:\Program Files\Microsoft Visual Studio\*\*\VC\Auxiliary\Build\vcvars64.bat' |
    Select-Object -First 1 -ExpandProperty FullName
if (-not $vcvars) { throw '未找到 vcvars64.bat（需要 Visual Studio 生成工具）' }

$cmake = (Get-Command cmake).Source
$pcdir = Join-Path $root 'lib\pkgconfig'
$prefix = "--prefix=`"$root`" --libdir=lib"
$nul = 'if errorlevel 1 exit /b 1'

# 子进程继承 PowerShell 的环境：这里就把 PATH 过滤好，批处理里只调 vcvars 与构建命令。
$env:PATH = "$toolDir;$cleanPath"
$pkgconf = Get-ChildItem (Join-Path $deps 'pkgconf') -Recurse -Filter 'pkg-config.exe' -ErrorAction Ignore |
    Select-Object -First 1 -ExpandProperty DirectoryName
if (-not $pkgconf) { throw '未找到便携 pkg-config（third_party/deps/pkgconf）' }
$env:PATH = "$pkgconf;$env:PATH"
$env:PKG_CONFIG_PATH = $pcdir
$env:PKG_CONFIG_LIBDIR = $pcdir

$lines = [System.Collections.Generic.List[string]]::new()
$lines.Add("call `"$vcvars`" >nul")

$libDir = Join-Path $root 'lib'
function Test-Built([string]$name) { return (Test-Path (Join-Path $libDir "$name.lib")) }

# ---- fribidi（meson, DLL）----
if (-not (Test-Built 'fribidi')) {
    $lines.Add("cd /d `"$src\fribidi-1.0.16`"")
    $lines.Add("meson setup `"$build\fribidi`" . --buildtype=release --default-library=shared " +
               "-Ddocs=false -Dtests=false -Dbin=false -Dc_args=/utf-8 $prefix")
    $lines.Add($nul)
    $lines.Add("meson compile -C `"$build\fribidi`"")
    $lines.Add($nul)
    $lines.Add("meson install -C `"$build\fribidi`"")
    $lines.Add($nul)
} else { Write-Host '跳过 fribidi（已构建）' }

# ---- freetype（cmake, DLL）----
$ftFlags = @(
    '-DCMAKE_BUILD_TYPE=Release',
    '-DBUILD_SHARED_LIBS=ON',
    '-DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreadedDLL',
    '-DFT_DISABLE_ZLIB=ON', '-DFT_DISABLE_BZIP2=ON', '-DFT_DISABLE_PNG=ON',
    '-DFT_DISABLE_HARFBUZZ=ON', '-DFT_DISABLE_BROTLI=ON', '-DFT_ENABLE_ERROR_STRINGS=ON',
    "-DCMAKE_INSTALL_PREFIX=`"$root`"", '-DCMAKE_INSTALL_LIBDIR=lib', '-DCMAKE_INSTALL_BINDIR=bin'
) -join ' '
# libunibreak 是静态库：编译参数对齐 libass（Release CRT）。
$ubFlags = @(
    '-DCMAKE_BUILD_TYPE=Release',
    '-DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreadedDLL',
    "-DCMAKE_INSTALL_PREFIX=`"$root`""
) -join ' '
if (-not (Test-Built 'freetype')) {
    $lines.Add("`"$cmake`" -S `"$src\freetype-VER-2-13-3`" -B `"$build\freetype`" -G Ninja $ftFlags")
    $lines.Add($nul)
    $lines.Add("`"$cmake`" --build `"$build\freetype`" --target install")
    $lines.Add($nul)
} else { Write-Host '跳过 freetype（已构建）' }

# ---- harfbuzz（cmake, DLL）----
$hbFlags = @(
    '-DCMAKE_BUILD_TYPE=Release',
    '-DBUILD_SHARED_LIBS=ON',
    '-DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreadedDLL',
    '-DHB_BUILD_UTILS=OFF', '-DHB_BUILD_TESTS=OFF', '-DHB_BUILD_SUBSET=OFF',
    '-DHB_HAVE_FREETYPE=ON', '-DHB_HAVE_GLIB=OFF', '-DHB_HAVE_ICU=OFF',
    "-DCMAKE_INSTALL_PREFIX=`"$root`"", '-DCMAKE_INSTALL_LIBDIR=lib', '-DCMAKE_INSTALL_BINDIR=bin'
) -join ' '
if (-not (Test-Built 'harfbuzz')) {
    $lines.Add("`"$cmake`" -S `"$src\harfbuzz-10.1.0`" -B `"$build\harfbuzz`" -G Ninja $hbFlags")
    $lines.Add($nul)
    $lines.Add("`"$cmake`" --build `"$build\harfbuzz`" --target install")
    $lines.Add($nul)
} else { Write-Host '跳过 harfbuzz（已构建）' }

# ---- libunibreak（自建 CMake 工程，静态库）----
# libass 用它做 CJK / 泰文断行；缺了它中文长句不会换行，会直接溢出画面。
# 上游只带 autotools / Makefile.msvc，这里生成一个最小 CMake 工程直接编静态库，
# 由 libass 静态链进 ass.dll（不需要额外运行库）。
$ubSrc = Join-Path $src 'libunibreak-6.1'
$ubProj = Join-Path $build 'libunibreak-cmake'
if (-not (Test-Built 'unibreak')) {
    New-Item -ItemType Directory -Force -Path $ubProj | Out-Null
    # CMake 里不能出现反斜杠路径（会被当成转义）。
    $ubSrcFwd = $ubSrc.Replace('\', '/')
    $rootFwd = $root.Replace('\', '/')
    $ubCmake = @"
cmake_minimum_required(VERSION 3.20)
project(unibreak C)
file(GLOB UB_SRC "$ubSrcFwd/src/*.c")
list(FILTER UB_SRC EXCLUDE REGEX ".*/tests[.]c$")
add_library(unibreak STATIC `${UB_SRC})
target_include_directories(unibreak PUBLIC "$ubSrcFwd/src")
install(TARGETS unibreak ARCHIVE DESTINATION lib)
install(FILES "$ubSrcFwd/src/linebreak.h" "$ubSrcFwd/src/wordbreak.h"
              "$ubSrcFwd/src/graphemebreak.h" "$ubSrcFwd/src/unibreakbase.h"
              "$ubSrcFwd/src/unibreakdef.h" DESTINATION include)
install(FILES "$ubProj/libunibreak.pc" DESTINATION lib/pkgconfig)
"@
    [System.IO.File]::WriteAllText((Join-Path $ubProj 'CMakeLists.txt'), ($ubCmake -replace '\\', '/'),
                                   [System.Text.ASCIIEncoding]::new())
    $pc = @"
prefix=$rootFwd
includedir=`${prefix}/include
libdir=`${prefix}/lib

Name: libunibreak
Description: Line breaking library for Unicode text
Version: 6.1
Libs: -L`${libdir} -lunibreak
Cflags: -I`${includedir}
"@
    [System.IO.File]::WriteAllText((Join-Path $ubProj 'libunibreak.pc'), $pc,
                                   [System.Text.ASCIIEncoding]::new())

    $lines.Add("`"$cmake`" -S `"$ubProj`" -B `"$build\libunibreak`" -G Ninja $ubFlags")
    $lines.Add($nul)
    $lines.Add("`"$cmake`" --build `"$build\libunibreak`" --target install")
    $lines.Add($nul)
} else { Write-Host '跳过 libunibreak（已构建）' }

# ---- libass（meson, DLL）----
if (-not (Test-Built 'ass')) {
    $lines.Add("cd /d `"$src\libass-0.17.3`"")
    $lines.Add("meson setup `"$build\libass`" . --buildtype=release --default-library=shared " +
               "-Dfontconfig=disabled -Ddirectwrite=enabled -Dasm=disabled -Dtest=false " +
               "-Dprofile=false -Dlibunibreak=enabled -Dc_args=/utf-8 $prefix")
    $lines.Add($nul)
    $lines.Add("meson compile -C `"$build\libass`"")
    $lines.Add($nul)
    $lines.Add("meson install -C `"$build\libass`"")
    $lines.Add($nul)
} else { Write-Host '跳过 libass（已构建）' }

$bat = Join-Path $build 'build.cmd'
$text = ($lines -join "`r`n") + "`r`n"
[System.IO.File]::WriteAllText($bat, $text, [System.Text.ASCIIEncoding]::new())
Write-Host "构建字幕依赖（$bat，$($lines.Count) 条命令）…"
& $env:ComSpec /c $bat
if ($LASTEXITCODE -ne 0) { throw "字幕依赖构建失败（退出码 $LASTEXITCODE）" }

Write-Host ''
Write-Host '产物：'
Get-ChildItem (Join-Path $root 'bin') -ErrorAction Ignore | Select-Object Name, Length | Format-Table
Get-ChildItem (Join-Path $root 'lib') -Filter '*.lib' -ErrorAction Ignore | Select-Object Name | Format-Table
Write-Host '完成。'
