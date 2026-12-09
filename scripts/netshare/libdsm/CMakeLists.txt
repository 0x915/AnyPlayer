# libdsm 0.4.3 的 MSVC 构建壳（libdsm 上游用 meson，且默认假设 POSIX）。
# 由 scripts/build-netshare-deps.ps1 传入：
#   LIBDSM_SRC         libdsm 源码目录
#   LIBTASN1_INCLUDE   libtasn1 头文件目录
#   LIBTASN1_LIB       libtasn1 静态库（t.asn1.lib）
cmake_minimum_required(VERSION 3.20)
project(cpap_libdsm C)

if (NOT LIBDSM_SRC OR NOT LIBTASN1_INCLUDE OR NOT LIBTASN1_LIB)
    message(FATAL_ERROR "缺少 LIBDSM_SRC / LIBTASN1_INCLUDE / LIBTASN1_LIB")
endif()

set(_here "${CMAKE_CURRENT_LIST_DIR}")

add_library(dsm SHARED
    "${LIBDSM_SRC}/src/hmac_md5.c"
    "${LIBDSM_SRC}/src/netbios_ns.c"
    "${LIBDSM_SRC}/src/netbios_query.c"
    "${LIBDSM_SRC}/src/netbios_session.c"
    "${LIBDSM_SRC}/src/netbios_utils.c"
    "${LIBDSM_SRC}/src/smb_buffer.c"
    "${LIBDSM_SRC}/src/smb_dir.c"
    "${LIBDSM_SRC}/src/smb_fd.c"
    "${LIBDSM_SRC}/src/smb_file.c"
    "${LIBDSM_SRC}/src/smb_message.c"
    "${LIBDSM_SRC}/src/smb_ntlm.c"
    "${LIBDSM_SRC}/src/smb_session_msg.c"
    "${LIBDSM_SRC}/src/smb_session.c"
    "${LIBDSM_SRC}/src/smb_share.c"
    "${LIBDSM_SRC}/src/smb_spnego.c"
    "${LIBDSM_SRC}/src/smb_stat.c"
    "${LIBDSM_SRC}/src/smb_trans2.c"
    "${LIBDSM_SRC}/src/smb_transport.c"
    "${LIBDSM_SRC}/src/smb_utils.c"
    "${LIBDSM_SRC}/contrib/mdx/md4.c"
    "${LIBDSM_SRC}/contrib/mdx/md5.c"
    "${LIBDSM_SRC}/contrib/rc4/rc4.c"
    "${LIBDSM_SRC}/compat/clock_gettime.c"
    "${LIBDSM_SRC}/compat/strlcpy.c"
    "${LIBDSM_SRC}/compat/strndup.c"
    "${_here}/spnego_asn1.c"
    "${_here}/shims/iconv.c"
    "${_here}/shims/pthread.c")

target_include_directories(dsm PRIVATE
    "${LIBDSM_SRC}/src" "${LIBDSM_SRC}/include" "${LIBDSM_SRC}/compat"
    "${LIBDSM_SRC}/contrib" "${LIBDSM_SRC}/contrib/spnego" "${LIBDSM_SRC}/contrib/mdx"
    "${LIBTASN1_INCLUDE}" "${_here}/shims" "${_here}")

# 关键：config.h 里先 include msvc_compat.h（ssize_t/alloca），
# 这样不需要 /FI（CMake 会给 /FI 参数加引号，MSVC 反而不认）。
target_compile_definitions(dsm PRIVATE
    _CRT_SECURE_NO_WARNINGS _WINSOCK_DEPRECATED_NO_WARNINGS
    WIN32_LEAN_AND_MEAN HAVE_CONFIG_H DLL_EXPORT ASN1_STATIC)
target_compile_options(dsm PRIVATE /W3)
target_link_libraries(dsm PRIVATE "${LIBTASN1_LIB}" ws2_32 mswsock iphlpapi)
