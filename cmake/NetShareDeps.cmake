# 网络文件共享依赖（libsmb2 + libcurl + libssh2）。
#
# 产物由 scripts/build-netshare-deps.ps1 生成到 third_party/deps/netshare：
#   include/  smb2/libsmb2.h、curl/curl.h
#   lib/      smb2.lib、libcurl_imp.lib（Windows）或 libsmb2/libcurl（Unix）
#   bin/      smb2.dll、libcurl.dll、libssh2.dll
#   share/    cacert.pem（HTTPS）
#
# 输出变量：
#   CPAP_NETSHARE_FOUND / CPAP_NETSHARE_INCLUDE_DIR / CPAP_NETSHARE_LIBRARIES

set(CPAP_NETSHARE_ROOT "${CMAKE_SOURCE_DIR}/third_party/deps/netshare"
    CACHE PATH "网络共享依赖目录（libsmb2 / libcurl / libssh2）")

set(CPAP_NETSHARE_FOUND OFF)
set(CPAP_NETSHARE_INCLUDE_DIR "${CPAP_NETSHARE_ROOT}/include")

if (EXISTS "${CPAP_NETSHARE_INCLUDE_DIR}/smb2/libsmb2.h"
    AND EXISTS "${CPAP_NETSHARE_INCLUDE_DIR}/curl/curl.h")
    if (WIN32)
        find_library(CPAP_SMB2_LIBRARY NAMES smb2 libsmb2
            HINTS "${CPAP_NETSHARE_ROOT}/lib" NO_DEFAULT_PATH)
        find_library(CPAP_CURL_LIBRARY NAMES libcurl_imp curl libcurl
            HINTS "${CPAP_NETSHARE_ROOT}/lib" NO_DEFAULT_PATH)
    else()
        find_library(CPAP_SMB2_LIBRARY NAMES smb2 libsmb2
            HINTS "${CPAP_NETSHARE_ROOT}/lib")
        find_library(CPAP_CURL_LIBRARY NAMES curl libcurl
            HINTS "${CPAP_NETSHARE_ROOT}/lib")
    endif()

    if (CPAP_SMB2_LIBRARY AND CPAP_CURL_LIBRARY)
        set(CPAP_NETSHARE_FOUND ON)
        set(CPAP_NETSHARE_LIBRARIES "${CPAP_SMB2_LIBRARY}" "${CPAP_CURL_LIBRARY}")
        set(CPAP_NETSHARE_HAS_SMB1 OFF)
        if (EXISTS "${CPAP_NETSHARE_INCLUDE_DIR}/bdsm.h")
            find_library(CPAP_DSM_LIBRARY NAMES dsm libdsm
                HINTS "${CPAP_NETSHARE_ROOT}/lib")
            if (CPAP_DSM_LIBRARY)
                set(CPAP_NETSHARE_HAS_SMB1 ON)
                list(APPEND CPAP_NETSHARE_LIBRARIES "${CPAP_DSM_LIBRARY}")
                # Android 常用 libdsm.a + libtasn1.a + libiconv.a（静态）。
                # Windows 的 dsm.dll 已经把 libtasn1 静态链进去，这里找不到就不加。
                find_library(CPAP_TASN1_LIBRARY NAMES tasn1 libtasn1
                    HINTS "${CPAP_NETSHARE_ROOT}/lib")
                if (CPAP_TASN1_LIBRARY)
                    list(APPEND CPAP_NETSHARE_LIBRARIES "${CPAP_TASN1_LIBRARY}")
                endif()
                find_library(CPAP_ICONV_LIBRARY NAMES iconv libiconv
                    HINTS "${CPAP_NETSHARE_ROOT}/lib")
                if (CPAP_ICONV_LIBRARY)
                    list(APPEND CPAP_NETSHARE_LIBRARIES "${CPAP_ICONV_LIBRARY}")
                endif()
            endif()
        endif()
        file(GLOB _cpap_netshare_runtime
            "${CPAP_NETSHARE_ROOT}/bin/*.dll"
            "${CPAP_NETSHARE_ROOT}/bin/*.so*"
            "${CPAP_NETSHARE_ROOT}/bin/*.dylib")
        list(APPEND CPAP_PIPELINE_RUNTIME_DLLS ${_cpap_netshare_runtime})
        set(CPAP_NETSHARE_RUNTIME_FILES ${_cpap_netshare_runtime})
        if (EXISTS "${CPAP_NETSHARE_ROOT}/share/cacert.pem")
            list(APPEND CPAP_PIPELINE_RUNTIME_DLLS
                "${CPAP_NETSHARE_ROOT}/share/cacert.pem")
            list(APPEND CPAP_NETSHARE_RUNTIME_FILES
                "${CPAP_NETSHARE_ROOT}/share/cacert.pem")
        endif()
    endif()
endif()

message(STATUS "  NetShare:      ${CPAP_NETSHARE_FOUND} (libsmb2 + libcurl)")
