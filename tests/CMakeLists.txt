add_executable(cpap_input_tests test_input.cpp)
target_link_libraries(cpap_input_tests PRIVATE cpap_input_core)
cpap_set_warnings(cpap_input_tests)

add_test(NAME input_tests COMMAND cpap_input_tests)

# 组件级输入作用域测试（Qt offscreen）
add_executable(cpap_scope_tests test_input_scope.cpp)
target_link_libraries(cpap_scope_tests PRIVATE cpap_input_qt Qt6::Gui Qt6::Quick)
cpap_set_warnings(cpap_scope_tests)
add_test(NAME scope_tests COMMAND cpap_scope_tests)

# S1 验收工具：单帧解码 + libplacebo/Vulkan 渲染 → PNG（不注册为 ctest：
# 需要真实样本与可用 GPU，无法在无人值守环境稳定运行）。
if (TARGET cpap_pipeline_vulkan)
    add_executable(cpap_pipeline_frame pipeline_static_frame.cpp)
    target_link_libraries(cpap_pipeline_frame PRIVATE
        cpap_pipeline_ffmpeg
        cpap_pipeline_vulkan
        Qt6::Gui)
    cpap_set_warnings(cpap_pipeline_frame)

    # S2 前置验证：Qt Quick 直接使用我们创建的 VkDevice（单设备共享）。
    add_executable(cpap_qt_vk_share_test qt_vk_share_test.cpp)
    target_link_libraries(cpap_qt_vk_share_test PRIVATE
        cpap_pipeline_vulkan
        cpap_backend_native
        Qt6::Gui Qt6::Quick)
    target_include_directories(cpap_qt_vk_share_test PRIVATE ${Qt6Gui_PRIVATE_INCLUDE_DIRS})
    cpap_set_warnings(cpap_qt_vk_share_test)

    # MDK 可选后端探测：仅在 third_party/deps/mdk 存在时编译，不影响默认构建。
set(_cpap_mdk_root "${CMAKE_SOURCE_DIR}/third_party/deps/mdk")
if (TARGET cpap_pipeline_vulkan AND EXISTS "${_cpap_mdk_root}/lib/mdk.lib")
    add_executable(cpap_mdk_probe mdk_probe.cpp)
    target_include_directories(cpap_mdk_probe PRIVATE
        "${_cpap_mdk_root}/include"
        ${CPAP_VULKAN_INCLUDE_DIR})
    target_link_libraries(cpap_mdk_probe PRIVATE
        cpap_pipeline_vulkan
        "${_cpap_mdk_root}/lib/mdk.lib"
        Qt6::Gui)
    cpap_set_warnings(cpap_mdk_probe)
    add_custom_command(TARGET cpap_mdk_probe POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${_cpap_mdk_root}/bin/mdk.dll"
                "$<TARGET_FILE_DIR:cpap_mdk_probe>/"
        COMMENT "Copying mdk.dll for the probe")
endif()

if (CPAP_PIPELINE_RUNTIME_DLLS)
    add_custom_command(TARGET cpap_pipeline_frame POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    ${CPAP_PIPELINE_RUNTIME_DLLS} "$<TARGET_FILE_DIR:cpap_pipeline_frame>"
            COMMENT "Copying FFmpeg/glslang runtime DLLs next to cpap_pipeline_frame")
        add_custom_command(TARGET cpap_qt_vk_share_test POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    ${CPAP_PIPELINE_RUNTIME_DLLS} "$<TARGET_FILE_DIR:cpap_qt_vk_share_test>"
            COMMENT "Copying runtime DLLs next to cpap_qt_vk_share_test")
    endif()
endif()

# 让 CTest 找到 Qt DLL（不修改全局环境）
set(_cpap_qt_bin "")
foreach(_prefix IN LISTS CMAKE_PREFIX_PATH)
    if (EXISTS "${_prefix}/bin/Qt6Core.dll" OR EXISTS "${_prefix}/bin/Qt6Cored.dll")
        set(_cpap_qt_bin "${_prefix}/bin")
    endif()
endforeach()

if (_cpap_qt_bin)
    set_tests_properties(scope_tests PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${_cpap_qt_bin}")
else()
    set_tests_properties(scope_tests PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()

# 应用把 Qt DLL 部署到 build/ 后，Qt 以前缀=exe 目录查找插件；
# 测试需要 offscreen 插件，显式复制到 platforms/。
if (_cpap_qt_bin)
    get_filename_component(_cpap_qt_prefix "${_cpap_qt_bin}" DIRECTORY)
    file(GLOB _cpap_offscreen_plugins "${_cpap_qt_prefix}/plugins/platforms/qoffscreen*.dll")
    if (_cpap_offscreen_plugins)
        add_custom_command(TARGET cpap_scope_tests POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E make_directory
                    "$<TARGET_FILE_DIR:cpap_scope_tests>/platforms"
            COMMAND ${CMAKE_COMMAND} -E copy_if_different ${_cpap_offscreen_plugins}
                    "$<TARGET_FILE_DIR:cpap_scope_tests>/platforms/"
            COMMENT "Copying offscreen platform plugin for scope tests")
    endif()
endif()






