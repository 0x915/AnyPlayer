add_executable(cpap_input_tests test_input.cpp)
target_link_libraries(cpap_input_tests PRIVATE cpap_input_core)
cpap_set_warnings(cpap_input_tests)

add_test(NAME input_tests COMMAND cpap_input_tests)

# 组件级输入作用域测试（Qt offscreen）
add_executable(cpap_scope_tests test_input_scope.cpp)
target_link_libraries(cpap_scope_tests PRIVATE cpap_input_qt Qt6::Gui Qt6::Quick)
cpap_set_warnings(cpap_scope_tests)
add_test(NAME scope_tests COMMAND cpap_scope_tests)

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
