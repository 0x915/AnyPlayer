# libtasn1 4.19.0 的静态库构建壳（上游需要 autotools；这里只编库，不编工具）。
# 由 scripts/build-netshare-deps.ps1 传入 LIBTASN1_SRC。
cmake_minimum_required(VERSION 3.20)
project(cpap_libtasn1 C)

if (NOT LIBTASN1_SRC)
    message(FATAL_ERROR "缺少 LIBTASN1_SRC")
endif()

set(_here "${CMAKE_CURRENT_LIST_DIR}")

# version.c 依赖 strverscmp；libdsm 不用 asn1_check_version，直接不编它。
add_library(tasn1 STATIC
    "${LIBTASN1_SRC}/lib/ASN1.c"
    "${LIBTASN1_SRC}/lib/coding.c"
    "${LIBTASN1_SRC}/lib/decoding.c"
    "${LIBTASN1_SRC}/lib/element.c"
    "${LIBTASN1_SRC}/lib/errors.c"
    "${LIBTASN1_SRC}/lib/gstr.c"
    "${LIBTASN1_SRC}/lib/parser_aux.c"
    "${LIBTASN1_SRC}/lib/structure.c"
    "${LIBTASN1_SRC}/lib/gl/c-ctype.c")

target_include_directories(tasn1 PUBLIC
    "${LIBTASN1_SRC}/lib/includes"
    PRIVATE "${LIBTASN1_SRC}/lib" "${LIBTASN1_SRC}/lib/gl" "${_here}")
target_compile_definitions(tasn1 PRIVATE _CRT_SECURE_NO_WARNINGS HAVE_CONFIG_H)
