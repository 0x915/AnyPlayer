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

option(CPAP_WITH_MPV          "Build the libmpv backend"          ON)
option(CPAP_WITH_SDL3         "Build the SDL3 gamepad source"     OFF)
option(CPAP_BUILD_TESTS       "Build unit tests"                  ON)
option(CPAP_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" OFF)

if (ANDROID)
    # Android 首版使用 NullPlayer 验证 UI/输入；libmpv / SDL3 的 Android 构建后续接入
    set(CPAP_WITH_MPV OFF CACHE BOOL "" FORCE)
    set(CPAP_WITH_SDL3 OFF CACHE BOOL "" FORCE)
endif()

find_package(Qt6 6.5 REQUIRED COMPONENTS Core Gui Quick QuickControls2)
qt_standard_project_setup()

if (WIN32)
    enable_language(RC)
endif()

include(cmake/CompilerWarnings.cmake)

add_subdirectory(src)

if (CPAP_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()

message(STATUS "cpAnyPlayer ${PROJECT_VERSION}")
message(STATUS "  Qt:            ${Qt6_VERSION}")
message(STATUS "  libmpv:        ${CPAP_WITH_MPV}")
message(STATUS "  SDL3 gamepad:  ${CPAP_WITH_SDL3}")
