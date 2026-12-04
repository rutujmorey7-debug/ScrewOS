add_library(screw_test_support STATIC support/test_main.cpp)
target_include_directories(screw_test_support PUBLIC support)
target_compile_features(screw_test_support PUBLIC cxx_std_17)
screw_target_warnings(screw_test_support)

function(screw_add_unit_test name)
  add_executable(${name} ${name}.cpp)
  target_link_libraries(${name} PRIVATE screw::core screw::root screw::explorer screw::motion screw::packaging screw::appfs screw::desktop screw::ai screw_test_support)
  screw_target_warnings(${name})
  add_test(NAME ${name} COMMAND ${name})
endfunction()

screw_add_unit_test(test_logger)
screw_add_unit_test(test_ai)
screw_add_unit_test(test_ai_tools)
screw_add_unit_test(test_ai_agent)
screw_add_unit_test(test_aid)
screw_add_unit_test(test_calculator)
target_compile_definitions(test_ai PRIVATE SCREW_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data")
screw_add_unit_test(test_config)
screw_add_unit_test(test_system_info)
screw_add_unit_test(test_event_bus)
screw_add_unit_test(test_monitors)
screw_add_unit_test(test_permissions)
screw_add_unit_test(test_filesystem_monitor)
screw_add_unit_test(test_services)
screw_add_unit_test(test_integrity)
screw_add_unit_test(test_audit_log)
screw_add_unit_test(test_atomic_write)
screw_add_unit_test(test_backup_store)
screw_add_unit_test(test_root_manager)
screw_add_unit_test(test_root_helper)
screw_add_unit_test(test_explorer_paths)
screw_add_unit_test(test_explorer_listing)
screw_add_unit_test(test_explorer_preview)
screw_add_unit_test(test_explorer_search_usage)
screw_add_unit_test(test_explorer_operations)
screw_add_unit_test(test_json)
screw_add_unit_test(test_motion)
screw_add_unit_test(test_packaging)
screw_add_unit_test(test_appfs_safe_fs)
screw_add_unit_test(test_appfs)
screw_add_unit_test(test_window_manager)
screw_add_unit_test(test_theme)
screw_add_unit_test(test_system_status)

# Control Center command-line and offscreen smoke tests (no display needed).
if(TARGET screw-control-center)
  add_test(NAME control_center_version COMMAND screw-control-center --version)
  set_tests_properties(control_center_version PROPERTIES PASS_REGULAR_EXPRESSION "SCREW OS 0\\.3\\.0")

  add_test(NAME control_center_print_info COMMAND screw-control-center --print-info)
  set_tests_properties(control_center_print_info PROPERTIES PASS_REGULAR_EXPRESSION "Kernel.*Linux")

  add_test(NAME control_center_offscreen_smoke COMMAND screw-control-center --smoke)
  set_tests_properties(control_center_offscreen_smoke PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
    TIMEOUT 30)
endif()

if(TARGET screw-explorer)
  add_test(NAME explorer_offscreen_smoke COMMAND screw-explorer --smoke /usr)
  set_tests_properties(explorer_offscreen_smoke PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
    PASS_REGULAR_EXPRESSION "explorer smoke: path=/usr rows=[1-9]"
    TIMEOUT 30)
endif()

if(TARGET screw-control-center)
  set(CMAKE_AUTOMOC ON)
  add_executable(test_motion_dialog test_motion_dialog.cpp)
  target_link_libraries(test_motion_dialog PRIVATE screw::control_center_ui)
  screw_target_warnings(test_motion_dialog)
  add_test(NAME test_motion_dialog COMMAND test_motion_dialog)
  set_tests_properties(test_motion_dialog PROPERTIES TIMEOUT 30)
endif()

if(TARGET screw-shell)
  # Volume control (taskbar): parsing and the command path, with fake wpctl/amixer scripts.
  add_executable(test_volume_control test_volume_control.cpp ${CMAKE_SOURCE_DIR}/desktop/shell/volume_control.cpp)
  target_include_directories(test_volume_control PRIVATE ${CMAKE_SOURCE_DIR}/desktop/shell)
  target_link_libraries(test_volume_control PRIVATE Qt6::Core screw_test_support)
  screw_target_warnings(test_volume_control)
  add_test(NAME test_volume_control COMMAND test_volume_control)
  set_tests_properties(test_volume_control PROPERTIES TIMEOUT 60)
  add_executable(test_system_controls test_system_controls.cpp ${CMAKE_SOURCE_DIR}/desktop/shell/system_controls.cpp)
  target_include_directories(test_system_controls PRIVATE ${CMAKE_SOURCE_DIR}/desktop/shell)
  target_link_libraries(test_system_controls PRIVATE Qt6::Core screw_test_support)
  screw_target_warnings(test_system_controls)
  add_test(NAME test_system_controls COMMAND test_system_controls)
  set_tests_properties(test_system_controls PROPERTIES TIMEOUT 90)
  add_executable(test_desktop_ai test_desktop_ai.cpp)
  target_include_directories(test_desktop_ai PRIVATE ${CMAKE_SOURCE_DIR}/desktop/shell)
  target_link_libraries(test_desktop_ai PRIVATE screw_shell_aidesk screw::ai screw::core Qt6::Widgets screw_test_support)
  screw_target_warnings(test_desktop_ai)
  add_test(NAME test_desktop_ai COMMAND test_desktop_ai)
  set_tests_properties(test_desktop_ai PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 180)
  # Opens three apps in an offscreen shell and checks that they are really visible.
  add_test(NAME shell_offscreen_smoke
    COMMAND screw-shell --windowed 1280x800 --smoke --config ${CMAKE_CURRENT_BINARY_DIR}/shell_smoke.conf)
  set_tests_properties(shell_offscreen_smoke PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;HOME=${CMAKE_CURRENT_BINARY_DIR}"
    PASS_REGULAR_EXPRESSION "SMOKE OK"
    TIMEOUT 60)
endif()

add_executable(aid_sandbox_probe aid_sandbox_probe.cpp)
target_link_libraries(aid_sandbox_probe PRIVATE screw::ai)
screw_target_warnings(aid_sandbox_probe)

if(TARGET screw-aid AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/data/tiny-random.gguf" AND SCREW_LLAMA_DIR AND EXISTS "${SCREW_LLAMA_DIR}/build/src/libllama.a")
  add_test(NAME aid_service_smoke COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/aid_service_smoke.sh $<TARGET_FILE:screw-aid> $<TARGET_FILE:screw-ai>
           ${CMAKE_CURRENT_SOURCE_DIR}/data/tiny-random.gguf $<TARGET_FILE:aid_sandbox_probe>)
  set_tests_properties(aid_service_smoke PROPERTIES PASS_REGULAR_EXPRESSION "AID SERVICE SMOKE OK|SKIP" TIMEOUT 120)
endif()
