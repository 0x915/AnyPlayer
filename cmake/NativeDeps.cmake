# NativePipeline 依赖探测（FFmpeg + libplacebo/Vulkan）。
#
# 依赖全部落在 third_party/deps（已被 .gitignore 忽略），由
# scripts/fetch-native-deps.ps1 下载/构建；发行包只带运行库（bin/）。
#
# 输出变量：
#   CPAP_NATIVE_DEPS_READY     所有依赖齐全
#   CPAP_FFMPEG_INCLUDE_DIRS / CPAP_FFMPEG_LIBRARIES
#   CPAP_LIBPLACEBO_INCLUDE_DIR / CPAP_LIBPLACEBO_LIBRARY
#   CPAP_VULKAN_INCLUDE_DIR / CPAP_VULKAN_LIBRARY
#   CPAP_PIPELINE_RUNTIME_DLLS 需要复制到输出目录的运行库

set(CPAP_DEPS_DIR "${CMAKE_SOURCE_DIR}/third_party/deps"
    CACHE PATH "本地原生依赖目录（FFmpeg / libplacebo / Vulkan SDK）")

set(CPAP_NATIVE_DEPS_READY OFF)

if (NOT WIN32)
    # S1 只在 Windows 上验收；Android/Linux 的实现按阶段计划补齐。
    return()
endif()

# ---- FFmpeg（LGPL shared） ----
set(_cpap_ffmpeg_root "${CPAP_DEPS_DIR}/ffmpeg")
find_path(CPAP_FFMPEG_INCLUDE_DIR
    NAMES libavcodec/avcodec.h
    HINTS "${_cpap_ffmpeg_root}/include")
find_library(CPAP_AVCODEC_LIBRARY NAMES avcodec HINTS "${_cpap_ffmpeg_root}/lib")
find_library(CPAP_AVFORMAT_LIBRARY NAMES avformat HINTS "${_cpap_ffmpeg_root}/lib")
find_library(CPAP_AVUTIL_LIBRARY NAMES avutil HINTS "${_cpap_ffmpeg_root}/lib")
find_library(CPAP_SWSCALE_LIBRARY NAMES swscale HINTS "${_cpap_ffmpeg_root}/lib")
find_library(CPAP_SWRESAMPLE_LIBRARY NAMES swresample HINTS "${_cpap_ffmpeg_root}/lib")

if (CPAP_FFMPEG_INCLUDE_DIR AND CPAP_AVCODEC_LIBRARY AND CPAP_AVFORMAT_LIBRARY
    AND CPAP_AVUTIL_LIBRARY AND CPAP_SWSCALE_LIBRARY AND CPAP_SWRESAMPLE_LIBRARY)
    set(CPAP_FFMPEG_INCLUDE_DIRS "${CPAP_FFMPEG_INCLUDE_DIR}")
    set(CPAP_FFMPEG_LIBRARIES
        "${CPAP_AVFORMAT_LIBRARY}"
        "${CPAP_AVCODEC_LIBRARY}"
        "${CPAP_SWSCALE_LIBRARY}"
        "${CPAP_SWRESAMPLE_LIBRARY}"
        "${CPAP_AVUTIL_LIBRARY}")
    set(CPAP_FFMPEG_FOUND ON)
    file(GLOB _cpap_ffmpeg_dlls "${_cpap_ffmpeg_root}/bin/*.dll")
    list(APPEND CPAP_PIPELINE_RUNTIME_DLLS ${_cpap_ffmpeg_dlls})
else()
    set(CPAP_FFMPEG_FOUND OFF)
endif()

# ---- Vulkan SDK（头文件 + 导入库 + glslang） ----
set(_cpap_vk_candidates "$ENV{VULKAN_SDK}" "${CPAP_DEPS_DIR}/vulkan-sdk")
# LunarG 安装器默认装到 C:/VulkanSDK/<版本>：取版本号最大的一个。
file(GLOB _cpap_vk_installed LIST_DIRECTORIES true "C:/VulkanSDK/*")
list(SORT _cpap_vk_installed)
list(REVERSE _cpap_vk_installed)
list(APPEND _cpap_vk_candidates ${_cpap_vk_installed})

foreach(_cand IN LISTS _cpap_vk_candidates)
    if (_cand AND EXISTS "${_cand}/Include/vulkan/vulkan_core.h")
        set(CPAP_VULKAN_INCLUDE_DIR "${_cand}/Include")
        set(CPAP_VULKAN_LIBRARY "${_cand}/Lib/vulkan-1.lib")
        set(CPAP_GLSLANG_LIBRARY "${_cand}/Lib/glslang.lib")
        set(CPAP_SPIRV_LIBRARY "${_cand}/Lib/SPIRV.lib")
        set(CPAP_GLSLANG_LIMITS_LIBRARY "${_cand}/Lib/glslang-default-resource-limits.lib")
        set(_cpap_vk_bin "${_cand}/Bin")
        file(GLOB _cpap_vk_dlls
            "${_cpap_vk_bin}/glslang*.dll"
            "${_cpap_vk_bin}/SPIRV*.dll")
        list(APPEND CPAP_PIPELINE_RUNTIME_DLLS ${_cpap_vk_dlls})
        break()
    endif()
endforeach()

if (EXISTS "${CPAP_VULKAN_LIBRARY}")
    set(CPAP_VULKAN_FOUND ON)
else()
    set(CPAP_VULKAN_FOUND OFF)
endif()

# ---- libplacebo（动态库，内部静态链接 glslang） ----
# meson 产出 libplacebo.lib（导入库）+ bin/libplacebo-<ver>.dll，
# 因此先按文件名匹配，再退回 find_library。
set(_cpap_placebo_root "${CPAP_DEPS_DIR}/libplacebo")
find_path(CPAP_LIBPLACEBO_INCLUDE_DIR
    NAMES libplacebo/renderer.h
    HINTS "${_cpap_placebo_root}/include")

# 依赖目录可能被 scripts/fetch-native-deps.ps1 重建（静态库 → 动态库），
# 缓存里的旧路径要先失效，否则会一直沿用不存在的文件。
if (CPAP_LIBPLACEBO_LIBRARY AND NOT EXISTS "${CPAP_LIBPLACEBO_LIBRARY}")
    unset(CPAP_LIBPLACEBO_LIBRARY CACHE)
endif()

if (NOT CPAP_LIBPLACEBO_LIBRARY)
    file(GLOB _cpap_placebo_import_libs
        "${_cpap_placebo_root}/lib/libplacebo.lib"
        "${_cpap_placebo_root}/lib/placebo.lib")
    if (_cpap_placebo_import_libs)
        list(GET _cpap_placebo_import_libs 0 _cpap_placebo_lib)
        set(CPAP_LIBPLACEBO_LIBRARY "${_cpap_placebo_lib}" CACHE FILEPATH "libplacebo 导入库" FORCE)
    endif()
endif()
if (NOT CPAP_LIBPLACEBO_LIBRARY)
    find_library(CPAP_LIBPLACEBO_LIBRARY NAMES placebo HINTS "${_cpap_placebo_root}/lib")
endif()

file(GLOB _cpap_placebo_dlls "${_cpap_placebo_root}/bin/*.dll")
list(APPEND CPAP_PIPELINE_RUNTIME_DLLS ${_cpap_placebo_dlls})

if (CPAP_LIBPLACEBO_INCLUDE_DIR AND CPAP_LIBPLACEBO_LIBRARY)
    set(CPAP_LIBPLACEBO_FOUND ON)
else()
    set(CPAP_LIBPLACEBO_FOUND OFF)
endif()

# ---- 字幕：libass + freetype + harfbuzz + fribidi ----
# 构建方式见 scripts/build-subtitle-deps.ps1（全部 DLL，随发行包分发的只有运行库）。
# libass 自带 VSFilter 兼容的 ASS 渲染：样式、动画、特效、定位全部由它解释。
set(_cpap_subtitle_root "${CPAP_DEPS_DIR}/subtitle")
set(CPAP_ASS_INCLUDE_DIR "${_cpap_subtitle_root}/include" CACHE PATH "libass 头文件")
set(CPAP_ASS_LIBRARY "${_cpap_subtitle_root}/lib/ass.lib" CACHE FILEPATH "libass 导入库")
if (NOT EXISTS "${CPAP_ASS_INCLUDE_DIR}/ass/ass.h")
    find_path(CPAP_ASS_INCLUDE_DIR NAMES ass/ass.h HINTS "${_cpap_subtitle_root}/include")
endif()
if (NOT EXISTS "${CPAP_ASS_LIBRARY}")
    find_library(CPAP_ASS_LIBRARY NAMES ass HINTS "${_cpap_subtitle_root}/lib")
endif()
file(GLOB _cpap_subtitle_dlls "${_cpap_subtitle_root}/bin/*.dll")
list(APPEND CPAP_PIPELINE_RUNTIME_DLLS ${_cpap_subtitle_dlls})

if (CPAP_ASS_INCLUDE_DIR AND CPAP_ASS_LIBRARY)
    set(CPAP_SUBTITLE_FOUND ON)
else()
    set(CPAP_SUBTITLE_FOUND OFF)
endif()

if (CPAP_FFMPEG_FOUND AND CPAP_VULKAN_FOUND AND CPAP_LIBPLACEBO_FOUND AND CPAP_SUBTITLE_FOUND)
    set(CPAP_NATIVE_DEPS_READY ON)
endif()
message(STATUS "  FFmpeg:        ${CPAP_FFMPEG_FOUND}")
message(STATUS "  Vulkan SDK:    ${CPAP_VULKAN_FOUND} (${CPAP_VULKAN_INCLUDE_DIR})")
message(STATUS "  libplacebo:    ${CPAP_LIBPLACEBO_FOUND} (${CPAP_LIBPLACEBO_LIBRARY})")
message(STATUS "  libass:        ${CPAP_SUBTITLE_FOUND} (${CPAP_ASS_LIBRARY})")
