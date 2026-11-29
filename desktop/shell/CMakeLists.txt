set(CMAKE_AUTOMOC ON)
add_executable(screw-shell
  main.cpp theme_manager.cpp shell_context.cpp app_frame.cpp dock.cpp top_bar.cpp desktop_view.cpp
  builtin_apps.cpp shell_window.cpp
  theme_manager.h shell_context.h app_frame.h dock.h top_bar.h desktop_view.h shell_window.h app_registry.h builtin_apps.h)
target_link_libraries(screw-shell PRIVATE screw::desktop screw::explorer_ui screw::control_center_ui screw::appfs screw::motion screw::core Qt6::Widgets)
screw_target_warnings(screw-shell)
install(TARGETS screw-shell RUNTIME DESTINATION bin)

# Headless smoke test: opens three apps in an offscreen shell and checks they are really on screen.
add_test(NAME shell_smoke
  COMMAND screw-shell --windowed 1280x800 --smoke --config ${CMAKE_CURRENT_BINARY_DIR}/smoke.conf)
set_tests_properties(shell_smoke PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;HOME=${CMAKE_CURRENT_BINARY_DIR}" TIMEOUT 60)
