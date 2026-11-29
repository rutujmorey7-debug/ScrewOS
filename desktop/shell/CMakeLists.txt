set(CMAKE_AUTOMOC ON)
add_library(screw_shell_markup STATIC markup.cpp markup.h)
target_include_directories(screw_shell_markup PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(screw_shell_markup PUBLIC Qt6::Core screw::core)
screw_target_warnings(screw_shell_markup)

add_executable(screw-shell
  main.cpp ai_service.cpp ai_panel.cpp ai_service.h ai_panel.h theme_manager.cpp shell_context.cpp app_frame.cpp dock.cpp top_bar.cpp desktop_view.cpp
  builtin_apps.cpp shell_window.cpp
  theme_manager.h shell_context.h app_frame.h dock.h top_bar.h desktop_view.h shell_window.h app_registry.h builtin_apps.h)
target_link_libraries(screw-shell PRIVATE screw::desktop screw::explorer_ui screw::control_center_ui screw::appfs screw::motion screw::ai screw::core screw_shell_markup Qt6::Widgets)
screw_target_warnings(screw-shell)
install(TARGETS screw-shell RUNTIME DESTINATION bin)

