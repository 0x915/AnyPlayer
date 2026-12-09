cmake_minimum_required(VERSION 3.24)

project(cpAnyPlayer
    VERSION 0.1.0
    DESCRIPTION "Cross-platform media player with a platform-agnostic interaction layer"
    LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

option(CPAP_WITH_SDL3         "Build the SDL3 gamepad source"     OFF)
option(CPAP_WITH_FFMPEG_PIPELINE "FFmpeg + libplacebo/Vulkan 原生管线（唯一后端）" ON)
option(CPAP_WITH_NETSHARE     "Bundled network file sharing client (libsmb2/libcurl)" ON)
option(CPAP_BUILD_TESTS       "Build unit tests"                  ON)
option(CPAP_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" OFF)

if (ANDROID)
    # Android 首版不编译 SDL3。
    set(CPAP_WITH_SDL3 OFF CACHE BOOL "" FORCE)
endif()

find_package(Qt6 6.5 REQUIRED COMPONENTS Core Gui Quick QuickControls2 Network)
qt_standard_project_setup()

if (WIN32)
    enable_language(RC)
endif()

include(cmake/CompilerWarnings.cmake)

# 原生依赖探测放在顶层：src 与 tests 都需要同一组变量（DLL 复制、链接库）。
if (CPAP_WITH_FFMPEG_PIPELINE)
    include(cmake/NativeDeps.cmake)
endif()

if (CPAP_WITH_NETSHARE)
    include(cmake/NetShareDeps.cmake)
endif()

add_subdirectory(src)

if (CPAP_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()

message(STATUS "cpAnyPlayer ${PROJECT_VERSION}")
message(STATUS "  Qt:            ${Qt6_VERSION}")
message(STATUS "  SDL3:          ${CPAP_WITH_SDL3}")
message(STATUS "  SDL3 gamepad:  ${CPAP_WITH_SDL3}")
