# ---- core：不依赖 Qt ----
add_library(cpap_core STATIC
    core/src/log.cpp
)
target_include_directories(cpap_core PUBLIC core/include)
cpap_set_warnings(cpap_core)

# ---- pipeline：管线契约（纯头文件，三平台一致，不含 Vulkan/FFmpeg/平台类型） ----
add_library(cpap_pipeline_contract INTERFACE)
target_include_directories(cpap_pipeline_contract INTERFACE pipeline/include)

# ---- pipeline：网络共享客户端（libsmb2 + libcurl，动态库随包分发） ----
# net_file.cpp 总是编译（URL/凭据/factory）；后端在依赖齐全时才接进来。
add_library(cpap_pipeline_net STATIC pipeline/net/net_file.cpp)
target_include_directories(cpap_pipeline_net PUBLIC pipeline/include)
cpap_set_warnings(cpap_pipeline_net)

set(CPAP_NETSHARE_ENABLED OFF)
if (CPAP_NETSHARE_FOUND)
    target_sources(cpap_pipeline_net PRIVATE
        pipeline/net/smb_backend.cpp
        pipeline/net/curl_backend.cpp
    )
    target_include_directories(cpap_pipeline_net SYSTEM PRIVATE "${CPAP_NETSHARE_INCLUDE_DIR}")
    target_link_libraries(cpap_pipeline_net PRIVATE ${CPAP_NETSHARE_LIBRARIES})
    if (WIN32)
        # libdsm 的解析代码在 net 静态库里直接调用 winsock。
        target_link_libraries(cpap_pipeline_net PUBLIC ws2_32)
    elseif (ANDROID)
        # libdsm / 日志垫片。
        target_link_libraries(cpap_pipeline_net PUBLIC log)
    endif()
    target_compile_definitions(cpap_pipeline_net PUBLIC
        CPAP_NET_HAS_SMB=1
        CPAP_NET_HAS_CURL=1
        ASN1_STATIC=1)
    if (CPAP_NETSHARE_HAS_SMB1)
        target_sources(cpap_pipeline_net PRIVATE pipeline/net/smb1_backend.cpp)
        target_compile_definitions(cpap_pipeline_net PUBLIC CPAP_NET_HAS_SMB1=1)
    endif()
    set(CPAP_NETSHARE_ENABLED ON)
    message(STATUS "NetShare: enabled (libsmb2 + libcurl)")
else()
    message(STATUS "NetShare: 依赖不完整，跳过（运行 scripts/build-netshare-deps.ps1）")
endif()
target_link_libraries(cpap_pipeline_contract INTERFACE Qt6::Core)

# ---- pipeline：FFmpeg 解码 + libplacebo/Vulkan 渲染（三平台同一套） ----
set(CPAP_PIPELINE_ENABLED OFF)

if (CPAP_WITH_FFMPEG_PIPELINE AND CPAP_NATIVE_DEPS_READY)
    # 平台差异只有「首选哪个 AVHWDeviceType / surface 扩展名」，每个平台一份常量实现。
    if (WIN32)
        set(_cpap_platform_src
            pipeline/platform/win32/hw_preference_win32.cpp
            pipeline/platform/win32/hw_device_factory.cpp
            pipeline/platform/win32/vk_surface_ext_win32.cpp
            pipeline/platform/win32/gpu_video_texture.cpp
            pipeline/platform/win32/gpu_video_texture.h
            pipeline/platform/win32/d3d11_context.cpp
            pipeline/platform/win32/d3d11_context.h
            pipeline/platform/win32/d3d11_frame_planes.cpp
            pipeline/platform/win32/d3d11_frame_planes.h
            pipeline/platform/win32/system_fonts.cpp
            pipeline/platform/win32/wasapi_sink.cpp
            pipeline/platform/win32/wasapi_sink.h)
    elseif (ANDROID)
        set(_cpap_platform_src
            pipeline/platform/android/hw_preference_android.cpp
            pipeline/platform/android/hw_device_factory.cpp
            pipeline/platform/android/system_fonts.cpp
            pipeline/platform/android/vk_surface_ext_android.cpp)
    else()
        set(_cpap_platform_src
            pipeline/platform/linux/hw_preference_linux.cpp
            pipeline/platform/linux/hw_device_factory.cpp
            pipeline/platform/linux/system_fonts.cpp
            pipeline/platform/linux/vk_surface_ext_linux.cpp)
    endif()

    # 平台常量实现放独立目标，解码与渲染两侧共用（内部无平台宏、无 FFmpeg 头）。
    add_library(cpap_pipeline_platform STATIC ${_cpap_platform_src})
    target_include_directories(cpap_pipeline_platform
        PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}
        PRIVATE ${CPAP_VULKAN_INCLUDE_DIR} ${CPAP_LIBPLACEBO_INCLUDE_DIR}
                ${CPAP_FFMPEG_INCLUDE_DIRS})
    target_link_libraries(cpap_pipeline_platform PUBLIC cpap_pipeline_contract)
    if (WIN32)
        # 平台相关的 Vulkan 类型（共享句柄）需要该宏在 vulkan.h 之前生效。
        target_compile_definitions(cpap_pipeline_platform PRIVATE VK_USE_PLATFORM_WIN32_KHR)
    endif()
    cpap_set_warnings(cpap_pipeline_platform)

    add_library(cpap_pipeline_ffmpeg STATIC
        pipeline/ffmpeg/ffmpeg_common.cpp
        pipeline/ffmpeg/ffmpeg_common.h
        pipeline/ffmpeg/ffmpeg_demuxer.cpp
        pipeline/ffmpeg/ffmpeg_demuxer.h
        pipeline/ffmpeg/ffmpeg_decoder.cpp
        pipeline/ffmpeg/ffmpeg_decoder.h
        pipeline/ffmpeg/ffmpeg_audio_decoder.cpp
        pipeline/ffmpeg/ffmpeg_audio_decoder.h
        pipeline/ffmpeg/ffmpeg_subtitle_decoder.cpp
        pipeline/ffmpeg/ffmpeg_subtitle_decoder.h
        pipeline/ffmpeg/frame_grabber.cpp
        pipeline/ffmpeg/frame_grabber.h
        pipeline/ffmpeg/hw_preference.h
    )
    target_include_directories(cpap_pipeline_ffmpeg
        PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}
        PRIVATE ${CPAP_FFMPEG_INCLUDE_DIRS})
    target_link_libraries(cpap_pipeline_ffmpeg
        PUBLIC cpap_pipeline_contract cpap_pipeline_platform
        PRIVATE ${CPAP_FFMPEG_LIBRARIES})
    target_link_libraries(cpap_pipeline_ffmpeg PRIVATE cpap_pipeline_net)
    cpap_set_warnings(cpap_pipeline_ffmpeg)

    add_library(cpap_pipeline_vulkan STATIC
        pipeline/vulkan/vk_context.cpp
        pipeline/vulkan/vk_context.h
        pipeline/vulkan/placebo_renderer.cpp
        pipeline/vulkan/placebo_renderer.h
        pipeline/vulkan/vk_video_texture.cpp
        pipeline/vulkan/vk_video_texture.h
        pipeline/vulkan/vk_surface.h
    )
    # 头文件暴露 libplacebo/Vulkan 类型，包含路径必须是 PUBLIC 的。
    target_include_directories(cpap_pipeline_vulkan
        PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}
               ${CPAP_VULKAN_INCLUDE_DIR}
               ${CPAP_LIBPLACEBO_INCLUDE_DIR})
    # libplacebo 以动态库形式提供（内部已静态链接 glslang，避免 Debug/Release CRT 混链）。
    target_link_libraries(cpap_pipeline_vulkan
        PUBLIC cpap_pipeline_contract cpap_pipeline_platform
               ${CPAP_LIBPLACEBO_LIBRARY}
               ${CPAP_VULKAN_LIBRARY})
    if (WIN32)
        target_link_libraries(cpap_pipeline_vulkan PUBLIC shlwapi ole32 dbghelp)
    endif()
    cpap_set_warnings(cpap_pipeline_vulkan)

    # ---- 字幕：libass 封装与 ASS 生成（跨平台，唯一实现） ----
    add_library(cpap_pipeline_subtitle STATIC
        pipeline/subtitle/ass_engine.cpp
        pipeline/subtitle/ass_engine.h
        pipeline/subtitle/ass_script.cpp
        pipeline/subtitle/ass_script.h
        pipeline/subtitle/system_fonts.h
    )
    target_include_directories(cpap_pipeline_subtitle
        PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}
        PRIVATE ${CPAP_ASS_INCLUDE_DIR})
    target_link_libraries(cpap_pipeline_subtitle
        PUBLIC cpap_pipeline_contract
        PRIVATE ${CPAP_ASS_LIBRARY})
    cpap_set_warnings(cpap_pipeline_subtitle)

    # 字幕解码要用到 cpap_pipeline_ffmpeg 的封包格式，反向依赖在这里接上。
    target_link_libraries(cpap_pipeline_ffmpeg PUBLIC cpap_pipeline_subtitle)
    target_include_directories(cpap_pipeline_ffmpeg PRIVATE ${CPAP_ASS_INCLUDE_DIR})

    set(CPAP_PIPELINE_ENABLED ON)
    message(STATUS "NativePipeline: enabled (FFmpeg + libplacebo/Vulkan)")
else()
    message(STATUS "NativePipeline: 依赖不完整，跳过（运行 scripts/fetch-native-deps.ps1）")
endif()

# ---- input_core：归一化逻辑，不依赖 Qt ----
add_library(cpap_input_core STATIC
    input/src/action_map.cpp
    input/src/context_stack.cpp
    input/src/default_bindings.cpp
    input/src/gesture_recognizer.cpp
)
target_include_directories(cpap_input_core PUBLIC input/include)
target_link_libraries(cpap_input_core PUBLIC cpap_core)
cpap_set_warnings(cpap_input_core)

# ---- input_qt：Qt 事件适配与派发 ----
add_library(cpap_input_qt STATIC
    input/src/input_router.cpp
    input/src/input_scope.cpp
    input/src/remote_event.cpp
    input/include/cpap/input/input_router.h
    input/include/cpap/input/input_scope.h
    input/include/cpap/input/remote_event.h
)
target_link_libraries(cpap_input_qt PUBLIC cpap_input_core Qt6::Core Qt6::Gui Qt6::Quick)
cpap_set_warnings(cpap_input_qt)

# ---- player：Qt 门面 ----
add_library(cpap_player STATIC
    player/src/player_service.cpp
    player/include/cpap/player/player_service.h
)
target_link_libraries(cpap_player PUBLIC cpap_core cpap_pipeline_contract Qt6::Core Qt6::Gui Qt6::Quick)
target_include_directories(cpap_player PUBLIC player/include)
cpap_set_warnings(cpap_player)

# ---- backend: native（FFmpeg + libplacebo 渲染结果作为 QML 场景纹理） ----
if (CPAP_PIPELINE_ENABLED)
    add_library(cpap_backend_native STATIC
        backend/native/native_player.cpp
        backend/native/native_player.h
        backend/native/preview_thumbnailer.cpp
        backend/native/preview_thumbnailer.h
        backend/native/video_texture_item.cpp
        backend/native/video_texture_item.h
    )
    target_include_directories(cpap_backend_native PUBLIC backend/native)
    target_link_libraries(cpap_backend_native PUBLIC
        cpap_core cpap_player cpap_pipeline_vulkan cpap_pipeline_ffmpeg
        Qt6::Core Qt6::Gui Qt6::Quick)
    if (WIN32)
        # 零拷贝路径：直接采样 D3D11 纹理（需要 QRhi 的私有头）。
        target_sources(cpap_backend_native PRIVATE
            backend/native/d3d11_video_item.cpp
            backend/native/d3d11_video_item.h
        )
        target_include_directories(cpap_backend_native PRIVATE ${Qt6Gui_PRIVATE_INCLUDE_DIRS})
        target_link_libraries(cpap_backend_native PUBLIC cpap_pipeline_platform d3d11 dxgi)
    endif()
    cpap_set_warnings(cpap_backend_native)
endif()

# ---- backend: null ----
add_library(cpap_backend_null STATIC
    backend/null/src/null_player.cpp
    backend/null/include/cpap/backend/null/null_player.h
)
target_include_directories(cpap_backend_null PUBLIC backend/null/include)
target_link_libraries(cpap_backend_null PUBLIC cpap_core cpap_player Qt6::Core)
cpap_set_warnings(cpap_backend_null)

# ---- 手柄：SDL3（可选，使用官方 prebuilt devel 包） ----
set(CPAP_SDL3_ENABLED OFF)
if (CPAP_WITH_SDL3)
    set(CPAP_SDL3_ROOT "${CMAKE_SOURCE_DIR}/third_party/sdl3")
    if (EXISTS "${CPAP_SDL3_ROOT}/cmake/SDL3Config.cmake")
        set(SDL3_DIR "${CPAP_SDL3_ROOT}/cmake")
    endif()

    find_package(SDL3 CONFIG QUIET)

    if (NOT SDL3_FOUND)
        message(WARNING "SDL3 未找到：手柄支持关闭。运行 scripts/bootstrap.ps1 -WithSDL3 安装。")
    else()
        add_library(cpap_gamepad_sdl3 STATIC
            input/sdl3/src/sdl3_gamepad_source.cpp
            input/sdl3/include/cpap/input/sdl3/sdl3_gamepad_source.h
        )
        target_include_directories(cpap_gamepad_sdl3 PUBLIC input/sdl3/include)
        target_link_libraries(cpap_gamepad_sdl3 PUBLIC cpap_core Qt6::Core SDL3::SDL3)
        cpap_set_warnings(cpap_gamepad_sdl3)
        set(CPAP_SDL3_ENABLED ON)

        file(GLOB CPAP_SDL3_DLLS
            "${CPAP_SDL3_ROOT}/lib/x64/SDL3.dll"
            "${CPAP_SDL3_ROOT}/bin/SDL3.dll"
        )
    endif()
endif()

# ---- 应用 ----
qt_add_executable(cpap_app
    app/main.cpp
    app/crash_handler.cpp
    app/crash_handler.h
    app/app_controller.cpp
    app/app_controller.h
    app/settings_store.cpp
    app/settings_store.h
    app/persistence_manager.cpp
    app/persistence_manager.h
    app/file_list_model.cpp
    app/file_list_model.h
    app/file_places_model.cpp
    app/file_places_model.h
    app/ui_properties.cpp
    app/ui_properties.h
    app/ui_property.h
    app/translation_manager.cpp
    app/translation_manager.h
    app/screen_capture.cpp
    app/screen_capture.h
    remote/http_input_server.cpp
    remote/http_input_server.h
    remote/remote_control.cpp
    remote/remote_control.h
    remote/remote_cursor.cpp
    remote/remote_cursor.h
)

target_include_directories(cpap_app PRIVATE platform platform/readback app pipeline/include
    ${CMAKE_CURRENT_SOURCE_DIR} ${Qt6Gui_PRIVATE_INCLUDE_DIRS})
# 平台类：共享部分不含任何平台宏；每个平台一份实现，由 CMake 选择。
target_sources(cpap_app PRIVATE
    platform/platform.cpp
    platform/platform.h
    platform/video_output_item.cpp
    platform/video_output_item.h
    platform/readback/readback_video_output.cpp
    platform/readback/readback_video_output.h
)

if (WIN32)
    target_sources(cpap_app PRIVATE
        platform/win32/win_platform.cpp
        platform/win32/win_platform.h
        platform/win32/win_video_output.cpp
        platform/win32/win_video_output.h
    )
elseif (ANDROID)
    target_sources(cpap_app PRIVATE
        platform/android/android_platform.cpp
        platform/android/android_platform.h
        platform/android_jni.cpp
        platform/android_jni.h
        platform/android_content_uri.cpp
        platform/android_content_uri.h
        platform/android_file_picker.cpp
        platform/android_file_picker.h
    )
else()
    target_sources(cpap_app PRIVATE
        platform/linux/linux_platform.cpp
        platform/linux/linux_platform.h
    )
endif()

target_link_libraries(cpap_app PRIVATE
    cpap_input_qt
    cpap_player
    cpap_backend_null
    cpap_pipeline_net
    Qt6::Core Qt6::Gui Qt6::Quick Qt6::QuickControls2 Qt6::Network
)

target_compile_definitions(cpap_app PRIVATE
    CPAP_VERSION="${PROJECT_VERSION}"
)

if (ANDROID)
    set_target_properties(cpap_app PROPERTIES
        QT_ANDROID_PACKAGE_NAME "org.cpap.anyplayer"
        QT_ANDROID_APP_NAME "cpAnyPlayer"
        QT_ANDROID_VERSION_CODE 1
        QT_ANDROID_VERSION_NAME "${PROJECT_VERSION}"
        QT_ANDROID_MIN_SDK_VERSION 26
        QT_ANDROID_TARGET_SDK_VERSION 35
        QT_ANDROID_PACKAGE_SOURCE_DIR "${CMAKE_SOURCE_DIR}/android"
    )
endif()

if (CPAP_PIPELINE_ENABLED)
    target_link_libraries(cpap_app PRIVATE cpap_backend_native)
    target_compile_definitions(cpap_app PRIVATE CPAP_WITH_NATIVE_PIPELINE=1)
endif()
if (CPAP_SDL3_ENABLED)
    target_link_libraries(cpap_app PRIVATE cpap_gamepad_sdl3)
    target_compile_definitions(cpap_app PRIVATE CPAP_WITH_SDL3=1)
endif()

cpap_set_warnings(cpap_app)

# Windows：Per-Monitor V2 DPI 感知（嵌入自定义 manifest，关闭链接器默认 manifest）
if (MSVC)
    set(CPAP_MANIFEST_RC "${CMAKE_CURRENT_BINARY_DIR}/cpap_manifest.rc")
    file(WRITE "${CPAP_MANIFEST_RC}"
         "1 24 \"${CMAKE_CURRENT_SOURCE_DIR}/app/app.manifest\"\n")
    target_sources(cpap_app PRIVATE "${CPAP_MANIFEST_RC}")
    target_link_options(cpap_app PRIVATE "/MANIFEST:NO")
endif()

qt_add_resources(cpap_app "appicon"
    PREFIX "/"
    BASE "${CMAKE_CURRENT_SOURCE_DIR}/app/assets"
    FILES
        app/assets/app.png
)

# 翻译目录：translations/<locale>.json（Crowdin 的同步目录）。
# 内置一份 zh_CN 作为兜底，同时构建后把整个目录拷到可执行文件旁，
# 这样 Crowdin 下载的新语言无需重新打包也能被运行时发现。
qt_add_resources(cpap_app "i18n"
    PREFIX "/"
    BASE "${CMAKE_CURRENT_SOURCE_DIR}/../translations"
    FILES
        ../translations/zh_CN.json
)

add_custom_command(TARGET cpap_app POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:cpap_app>/translations"
    COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${CMAKE_CURRENT_SOURCE_DIR}/../translations"
            "$<TARGET_FILE_DIR:cpap_app>/translations"
    COMMENT "同步 translations/ 到输出目录"
)

# QML 资源（BASE 使别名保持 qml/... 前缀）
qt_add_resources(cpap_app "qml"
    PREFIX "/"
    BASE "${CMAKE_CURRENT_SOURCE_DIR}/ui"
    FILES
        ui/qml/Main.qml
        ui/qml/theme/Mpc.qml
        ui/qml/theme/MpcTheme.js
        ui/qml/theme/UiGeometry.js
        ui/qml/components/ToolbarCatalog.js
        ui/qml/components/MpcButton.qml
        ui/qml/components/MpcCheckBox.qml
        ui/qml/components/MpcComboBox.qml
        ui/qml/components/MpcContextMenu.qml
        ui/qml/components/MpcControlBar.qml
        ui/qml/components/MpcGroupBox.qml
        ui/qml/components/MpcIconButton.qml
        ui/qml/components/MpcMenu.qml
        ui/qml/components/MpcMenuItem.qml
        ui/qml/components/MpcMenuSeparator.qml
        ui/qml/components/MpcSeekBar.qml
        ui/qml/components/MpcSlider.qml
        ui/qml/components/MpcTextField.qml
        ui/qml/components/MpcTree.qml
        ui/qml/components/FloatingPanel.qml
        ui/qml/components/SidePanel.qml
        ui/qml/components/PanelTabBar.qml
        ui/qml/components/PanelFileBrowser.qml
        ui/qml/components/FileBrowser.qml
        ui/qml/components/filebrowser/ToolChip.qml
        ui/qml/components/filebrowser/PathBar.qml
        ui/qml/components/filebrowser/PlaceList.qml
        ui/qml/components/filebrowser/FileRow.qml
        ui/qml/components/filebrowser/FileListHeader.qml
        ui/qml/components/PreviewBubble.qml
        ui/qml/components/RemoteCursor.qml
        ui/qml/components/VideoSurface.qml
        ui/qml/components/VideoSurfaceTexture.qml
        ui/qml/components/WindowControl.qml
        ui/qml/components/options/OptCheck.qml
        ui/qml/components/options/OptCombo.qml
        ui/qml/components/options/OptField.qml
        ui/qml/components/options/OptPlaceholder.qml
        ui/qml/components/options/OptRow.qml
        ui/qml/components/options/OptSlider.qml
        ui/qml/dialogs/OptionsPanel.qml
        ui/qml/dialogs/OptionsDialog.qml
        ui/qml/views/FileManagerView.qml
)

qt_add_resources(cpap_app "icons"
    PREFIX "/"
    BASE "${CMAKE_CURRENT_SOURCE_DIR}/ui"
    FILES
        ui/icons/close.svg
        ui/icons/folder.svg
        ui/icons/forward.svg
        ui/icons/fullscreen.svg
        ui/icons/mute.svg
        ui/icons/next.svg
        ui/icons/pause.svg
        ui/icons/play.svg
        ui/icons/panel-left.svg
        ui/icons/panel-right.svg
        ui/icons/playlist.svg
        ui/icons/prev.svg
        ui/icons/rewind.svg
        ui/icons/settings.svg
        ui/icons/stop.svg
        ui/icons/volume.svg
)

# 开发期保留控制台，便于看日志；发布构建不带控制台窗口
if (CMAKE_BUILD_TYPE STREQUAL "Debug")
    set_target_properties(cpap_app PROPERTIES WIN32_EXECUTABLE FALSE)
else()
    set_target_properties(cpap_app PROPERTIES WIN32_EXECUTABLE TRUE)
endif()

if (CPAP_SDL3_DLLS)
    add_custom_command(TARGET cpap_app POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${CPAP_SDL3_DLLS} $<TARGET_FILE_DIR:cpap_app>
        COMMENT "Copying SDL3 runtime DLL"
    )
endif()

# Windows：把 Qt 运行库、平台插件和 QML 模块部署到 exe 旁边，
# 这样直接双击/运行 cpap_app.exe 不再依赖 PATH 里的 Qt bin。
if (WIN32 AND NOT ANDROID)
    get_target_property(_cpap_qmake Qt6::qmake IMPORTED_LOCATION)
    if (_cpap_qmake)
        get_filename_component(_cpap_qt_bin "${_cpap_qmake}" DIRECTORY)
    endif()
    find_program(CPAP_WINDEPLOYQT NAMES windeployqt HINTS "${_cpap_qt_bin}")
    if (CPAP_WINDEPLOYQT)
        add_custom_command(TARGET cpap_app POST_BUILD
            COMMAND "${CPAP_WINDEPLOYQT}"
                    --no-translations
                    --no-compiler-runtime
                    --qmldir "${CMAKE_CURRENT_SOURCE_DIR}/ui/qml"
                    "$<TARGET_FILE:cpap_app>"
            COMMENT "Deploying Qt runtime and QML modules next to cpap_app.exe"
            VERBATIM
        )
        # QML 模块由程序启动时把 <exe>/qml 加入 import path（见 main.cpp），
        # 不写 qt.conf：保留 Qt 默认插件搜索路径，测试的 offscreen 插件才能正常加载。
    else()
        message(WARNING "windeployqt not found: running cpap_app.exe will require Qt bin on PATH")
    endif()
endif()

# 网络共享运行库（libsmb2/libcurl/libssh2 + cacert.pem）跟着 exe 走。
if (CPAP_NETSHARE_ENABLED AND CPAP_NETSHARE_RUNTIME_FILES)
    add_custom_command(TARGET cpap_app POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                ${CPAP_NETSHARE_RUNTIME_FILES} $<TARGET_FILE_DIR:cpap_app>
        COMMENT "Copying network share runtime")
endif()

# ---- 发行版目录（bin/）：结构与发布包完全一致 ----
# 每次构建都会把最新的 exe 与全部运行期依赖同步进 CPAP_DIST_DIR：
#   bin/
#   ├─ cpap_app.exe
#   ├─ Qt6*.dll、platforms/、qml/ ...   （windeployqt 部署）
#   ├─ FFmpeg / libplacebo / libass 等管线运行库
#   └─ SDL3.dll                         （若启用）
# 新增依赖后重新构建即可，windeployqt 会重新部署该目录。
option(CPAP_SYNC_DIST "Mirror the built app and its runtime into a release-layout dist folder" ON)
option(CPAP_SYNC_DIST_DEBUG "Also mirror Debug builds into the dist folder" OFF)
set(CPAP_DIST_DIR "${CMAKE_SOURCE_DIR}/bin"
    CACHE PATH "Release-layout dist folder (cpap_app.exe + Qt runtime + qml/)")

if (CPAP_SYNC_DIST AND WIN32 AND NOT ANDROID)
    set(_cpap_dist "${CPAP_DIST_DIR}")
    set(_cpap_sync_dist TRUE)

    # Debug 构建默认不覆盖发行镜像（否则调试版 exe 与 *d.dll 会混进去）。
    if (CMAKE_BUILD_TYPE STREQUAL "Debug" AND NOT CPAP_SYNC_DIST_DEBUG)
        set(_cpap_sync_dist FALSE)
        message(STATUS "dist sync: skipped for Debug build (set CPAP_SYNC_DIST_DEBUG=ON to override)")
    endif()

    if (_cpap_sync_dist)
        # 用 ALL 自定义目标而不是 POST_BUILD：自定义目标每次构建都会执行，
        # 因此即使只删掉了 bin/ 里的某个 DLL，重新构建也能补齐。
        set(_cpap_dist_cmds
            COMMAND ${CMAKE_COMMAND} -E make_directory "${_cpap_dist}"
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    "$<TARGET_FILE:cpap_app>" "${_cpap_dist}/"
        )

        if (CPAP_WINDEPLOYQT)
            list(APPEND _cpap_dist_cmds
                COMMAND "${CPAP_WINDEPLOYQT}"
                        --no-translations
                        --no-compiler-runtime
                        --qmldir "${CMAKE_CURRENT_SOURCE_DIR}/ui/qml"
                        "${_cpap_dist}/cpap_app.exe"
            )
        endif()

        if (CPAP_SDL3_DLLS)
            list(APPEND _cpap_dist_cmds
                COMMAND ${CMAKE_COMMAND} -E copy_if_different ${CPAP_SDL3_DLLS} "${_cpap_dist}/"
            )
        endif()

        # 管线运行库（FFmpeg / libplacebo / libass + freetype/harfbuzz/fribidi / spirv-cross）。
        # 漏了这一步，bin/ 里的 exe 会因为找不到 avcodec/ass 等 DLL 直接起不来。
        if (CPAP_PIPELINE_RUNTIME_DLLS)
            list(APPEND _cpap_dist_cmds
                COMMAND ${CMAKE_COMMAND} -E copy_if_different
                        ${CPAP_PIPELINE_RUNTIME_DLLS} "${_cpap_dist}/"
            )
        endif()

        # 翻译目录：Crowdin 下载的新语言放进来即可生效，不必重新打包。
        list(APPEND _cpap_dist_cmds
            COMMAND ${CMAKE_COMMAND} -E make_directory "${_cpap_dist}/translations"
            COMMAND ${CMAKE_COMMAND} -E copy_directory
                    "${CMAKE_CURRENT_SOURCE_DIR}/../translations"
                    "${_cpap_dist}/translations"
        )

        add_custom_target(cpap_dist ALL
            ${_cpap_dist_cmds}
            DEPENDS cpap_app
            COMMENT "Syncing release layout to ${_cpap_dist}"
            VERBATIM
        )
    endif()
endif()












