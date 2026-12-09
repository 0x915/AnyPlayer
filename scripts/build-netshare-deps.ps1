#requires -Version 7.0
<#
.SYNOPSIS
    下载并构建网络共享客户端的自带运行库（SMB1/SMB2/3 + SFTP/FTP/WebDAV）。

.DESCRIPTION
    产物全部位于 third_party/deps/netshare（.gitignore 已排除），发行包只带运行库：

      include/  smb2/、curl/、bdsm/、libtasn1.h、libssh2.h
      lib/      smb2.lib、libcurl_imp.lib、libssh2.lib、dsm.lib
      bin/      smb2.dll、libcurl.dll、libssh2.dll、dsm.dll
      share/    cacert.pem（HTTPS 用）

    版本：
      libsmb2 6.3.2（SMB2/3，自带 MD4/AES/HMAC，不依赖 OpenSSL）
      libdsm 0.4.3 + libtasn1 4.19.0（SMB1，legacy NAS）
      mbedTLS 3.6.2（静态链进 libssh2/libcurl）
      libssh2 1.11.1（SFTP）
      libcurl 8.11.1（FTP/FTPS/HTTP(S)/WebDAV，SFTP 也由它走 libssh2）
      cacert.pem（curl.se CA 包）

    libdsm 上游是 meson + POSIX（pthread/iconv/unistd）；Windows 上这里用
    scripts/netshare/libdsm 下的 shims + CMake 壳直接产出 MSVC DLL。
#>
param(
    [switch]$Force
)

$ErrorActionPreference = 'Stop'

$repo = Split-Path -Parent $PSScriptRoot
$deps = Join-Path $repo 'third_party\deps'
$root = Join-Path $deps 'netshare'
$dl = Join-Path $deps 'dl'
$work = Join-Path $env:TEMP 'cpap-netshare-build'
New-Item -ItemType Directory -Force -Path $deps, $dl, $root, $work | Out-Null
if ($Force) { Remove-Item $work -Recurse -Force -ErrorAction Ignore; New-Item -ItemType Directory -Force -Path $work | Out-Null }

$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$vcvars = Join-Path (& $vswhere -latest -property installationPath) 'VC\Auxiliary\Build\vcvars64.bat'
if (-not (Test-Path $vcvars)) { throw "找不到 vcvars64.bat" }
$tar = 'C:\Windows\System32\tar.exe'

function Get-Source([string]$url, [string]$name) {
    $archive = Join-Path $dl $name
    if (-not (Test-Path $archive) -or $Force) {
        Write-Host "下载 $url"
        & curl.exe -L --fail --silent --show-error -o $archive $url
        if ($LASTEXITCODE -ne 0) { throw "下载失败: $url" }
    }
    return $archive
}

function Expand-Source([string]$archive, [string]$dirName) {
    $dest = Join-Path $work $dirName
    if (-not (Test-Path $dest)) {
        New-Item -ItemType Directory -Force -Path $dest | Out-Null
        & $tar -xf $archive -C $dest
        if ($LASTEXITCODE -ne 0) { throw "解包失败: $archive" }
    }
    return (Get-ChildItem $dest -Directory | Select-Object -First 1).FullName
}

function Invoke-Build([string]$command) {
    & $env:ComSpec /c "call `"$vcvars`" >nul && $command"
    if ($LASTEXITCODE -ne 0) { throw "构建失败: $command" }
}

function Invoke-CMake([string]$source, [string]$build, [string[]]$options) {
    $cmakeArgs = ($options | ForEach-Object { "`"$_`"" }) -join ' '
    Invoke-Build "cmake -S `"$source`" -B `"$build`" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreadedDLL $cmakeArgs"
    Invoke-Build "cmake --build `"$build`""
}

$smb2Archive = Get-Source 'https://github.com/sahlberg/libsmb2/archive/refs/tags/libsmb2-6.3.2.tar.gz' 'libsmb2.tar.gz'
$mbedArchive = Get-Source 'https://github.com/Mbed-TLS/mbedtls/releases/download/mbedtls-3.6.2/mbedtls-3.6.2.tar.bz2' 'mbedtls.tar.bz2'
$sshArchive = Get-Source 'https://github.com/libssh2/libssh2/releases/download/libssh2-1.11.1/libssh2-1.11.1.tar.gz' 'libssh2.tar.gz'
$curlArchive = Get-Source 'https://github.com/curl/curl/releases/download/curl-8_11_1/curl-8.11.1.tar.gz' 'curl.tar.gz'
$tasn1Archive = Get-Source 'https://ftp.gnu.org/gnu/libtasn1/libtasn1-4.19.0.tar.gz' 'libtasn1.tar.gz'
$dsmArchive = Get-Source 'https://github.com/videolabs/libdsm/archive/refs/tags/v0.4.3.tar.gz' 'libdsm.tar.gz'

$smb2Src = Expand-Source $smb2Archive 'libsmb2'
$mbedSrc = Expand-Source $mbedArchive 'mbedtls'
$sshSrc = Expand-Source $sshArchive 'libssh2'
$curlSrc = Expand-Source $curlArchive 'curl'
$tasn1Src = Expand-Source $tasn1Archive 'libtasn1'
$dsmSrc = Expand-Source $dsmArchive 'libdsm'

# libdsm 0.4.3 的 Windows x64 修补：
#  1) netbios_session::socket 是 int，Win64 的 SOCKET 会被截断；
#  2) 非阻塞 connect 用 errno 判断，Windows 要用 WSAGetLastError/WSAEWOULDBLOCK。
$netbiosHeader = Join-Path $dsmSrc 'src\netbios_session.h'
$headerText = Get-Content $netbiosHeader -Raw
$headerText = $headerText -replace 'int\s+socket;', 'intptr_t                socket;'
Set-Content $netbiosHeader -Value $headerText -NoNewline

$netbiosSource = Join-Path $dsmSrc 'src\netbios_session.c'
$sourceText = Get-Content $netbiosSource -Raw
if ($sourceText -notmatch 'WSAGetLastError') {
    $oldConnect = @'
    if (connect(s->socket, (struct sockaddr *)&s->remote_addr, sizeof(s->remote_addr)) <0)
    {
        if (errno != EINPROGRESS && errno != EINTR)
            goto error;
'@
    $newConnect = @'
    if (connect(s->socket, (struct sockaddr *)&s->remote_addr, sizeof(s->remote_addr)) <0)
    {
#ifdef _WIN32
        const int connect_error = WSAGetLastError();
        if (connect_error != WSAEWOULDBLOCK && connect_error != WSAEINPROGRESS
            && connect_error != WSAEINTR)
            goto error;
#else
        if (errno != EINPROGRESS && errno != EINTR)
            goto error;
#endif
'@
    if (-not $sourceText.Contains($oldConnect)) {
        throw 'libdsm 源码结构与预期不符（nonblocking connect 补丁失败）'
    }
    $sourceText = $sourceText.Replace($oldConnect, $newConnect)
    Set-Content $netbiosSource -Value $sourceText -NoNewline
}

# ---- libsmb2（自带 crypto） ----
$smb2Prefix = Join-Path $work 'libsmb2-install'
Invoke-CMake $smb2Src (Join-Path $work 'libsmb2-build') @(
    "-DBUILD_SHARED_LIBS=ON", "-DENABLE_EXAMPLES=OFF",
    "-DCMAKE_INSTALL_PREFIX=$smb2Prefix")
Invoke-Build "cmake --install `"$work\libsmb2-build`""

# ---- mbedTLS（静态，链进 libssh2/libcurl） ----
$mbedSrc2 = Join-Path $mbedSrc '.'
$mbedPrefix = Join-Path $work 'mbedtls-install'
Invoke-CMake $mbedSrc2 (Join-Path $work 'mbedtls-build') @(
    "-DENABLE_TESTING=OFF", "-DENABLE_PROGRAMS=OFF",
    "-DUSE_SHARED_MBEDTLS_LIBRARY=OFF", "-DUSE_STATIC_MBEDTLS_LIBRARY=ON",
    "-DCMAKE_INSTALL_PREFIX=$mbedPrefix")
Invoke-Build "cmake --install `"$work\mbedtls-build`""

# ---- libssh2（mbedTLS 后端） ----
$sshPrefix = Join-Path $work 'libssh2-install'
Invoke-CMake $sshSrc (Join-Path $work 'libssh2-build') @(
    "-DCRYPTO_BACKEND=mbedTLS", "-DCMAKE_PREFIX_PATH=$mbedPrefix",
    "-DBUILD_STATIC_LIBS=OFF", "-DBUILD_SHARED_LIBS=ON",
    "-DBUILD_EXAMPLES=OFF", "-DBUILD_TESTING=OFF",
    "-DCMAKE_SHARED_LINKER_FLAGS=bcrypt.lib",
    "-DCMAKE_INSTALL_PREFIX=$sshPrefix")
Invoke-Build "cmake --install `"$work\libssh2-build`""

# ---- libcurl（mbedTLS + libssh2；关文档/工具） ----
$curlPrefix = Join-Path $work 'curl-install'
Invoke-CMake $curlSrc (Join-Path $work 'curl-build') @(
    "-DCMAKE_PREFIX_PATH=$mbedPrefix;$sshPrefix",
    "-DBUILD_SHARED_LIBS=ON", "-DBUILD_STATIC_LIBS=OFF",
    "-DBUILD_CURL_EXE=OFF", "-DBUILD_TESTING=OFF",
    "-DBUILD_LIBCURL_DOCS=OFF", "-DBUILD_MISC_DOCS=OFF", "-DENABLE_CURL_MANUAL=OFF",
    "-DCURL_USE_MBEDTLS=ON", "-DCURL_USE_LIBSSH2=ON",
    "-DCURL_ZLIB=OFF", "-DCURL_BROTLI=OFF", "-DCURL_ZSTD=OFF",
    "-DUSE_NGHTTP2=OFF", "-DUSE_NGTCP2=OFF", "-DUSE_LIBIDN2=OFF",
    "-DCURL_USE_LIBPSL=OFF", "-DCURL_DISABLE_LDAP=ON", "-DCURL_DISABLE_MQTT=ON",
    "-DCURL_DISABLE_SMB=ON",
    "-DCMAKE_INSTALL_PREFIX=$curlPrefix")
Invoke-Build "cmake --install `"$work\curl-build`""

# ---- libtasn1（SMB1 的 ASN.1） ----
$tasn1Build = Join-Path $work 'libtasn1-build'
Invoke-CMake (Join-Path $PSScriptRoot 'netshare\libtasn1') $tasn1Build @(
    "-DLIBTASN1_SRC=$tasn1Src")

# ---- libdsm（SMB1 DLL） ----
$dsmBuild = Join-Path $work 'libdsm-build'
Invoke-CMake (Join-Path $PSScriptRoot 'netshare\libdsm') $dsmBuild @(
    "-DLIBDSM_SRC=$dsmSrc",
    "-DLIBTASN1_INCLUDE=$tasn1Src\lib\includes",
    "-DLIBTASN1_LIB=$tasn1Build\tasn1.lib")

# ---- 汇总到 third_party/deps/netshare ----
$include = Join-Path $root 'include'
$lib = Join-Path $root 'lib'
$bin = Join-Path $root 'bin'
$lic = Join-Path $root 'licenses'
New-Item -ItemType Directory -Force -Path $include, $lib, $bin, $lic, (Join-Path $root 'share') | Out-Null

Copy-Item "$smb2Prefix\include\smb2" $include -Recurse -Force
Copy-Item "$curlPrefix\include\curl" $include -Recurse -Force
Copy-Item "$sshPrefix\include\*" $include -Force
Copy-Item "$dsmSrc\include\bdsm" $include -Recurse -Force
Copy-Item "$dsmSrc\include\bdsm.h" $include -Force
Copy-Item "$tasn1Src\lib\includes\libtasn1.h" $include -Force

Copy-Item "$smb2Prefix\lib\smb2.lib" $lib -Force
Copy-Item "$curlPrefix\lib\libcurl_imp.lib" $lib -Force
Copy-Item "$sshPrefix\lib\libssh2.lib" $lib -Force
Copy-Item "$dsmBuild\dsm.lib" $lib -Force

Copy-Item "$smb2Prefix\bin\smb2.dll" $bin -Force
Copy-Item "$curlPrefix\bin\libcurl.dll" $bin -Force
Copy-Item "$sshPrefix\bin\libssh2.dll" $bin -Force
Copy-Item "$dsmBuild\dsm.dll" $bin -Force

Copy-Item "$smb2Src\LICENCE-LGPL-2.1.txt" "$lic\libsmb2-LGPL-2.1.txt" -Force
Copy-Item "$sshSrc\COPYING" "$lic\libssh2-COPYING.txt" -Force
Copy-Item "$curlSrc\COPYING" "$lic\curl-COPYING.txt" -Force
Copy-Item "$dsmSrc\COPYING" "$lic\libdsm-LGPL-2.1.txt" -Force
Copy-Item "$tasn1Src\COPYING" "$lic\libtasn1-LGPL-2.1.txt" -Force
Copy-Item "$mbedSrc\LICENSE" "$lic\mbedtls-Apache-2.0.txt" -Force
& curl.exe -L --fail --silent --show-error -o (Join-Path $root 'share\cacert.pem') 'https://curl.se/ca/cacert.pem'
if ($LASTEXITCODE -ne 0) { throw '下载 cacert.pem 失败' }

Write-Host "NetShare 依赖已生成：$root"
