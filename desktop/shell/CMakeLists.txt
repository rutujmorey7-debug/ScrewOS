set(CMAKE_AUTOMOC ON)
add_library(screw_shell_markup STATIC markup.cpp markup.h)
target_include_directories(screw_shell_markup PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(screw_shell_markup PUBLIC Qt6::Core screw::core)
screw_target_warnings(screw_shell_markup)

add_library(screw_shell_aidesk STATIC desktop_control.cpp desktop_control.h ai_cursor.cpp ai_cursor.h aid_connection.cpp aid_connection.h agent_panel.cpp agent_panel.h)
target_link_libraries(screw_shell_aidesk PUBLIC Qt6::Widgets screw::desktop screw::explorer_ui screw::control_center_ui screw::appfs screw::motion screw::ai screw::core)
set_target_properties(screw_shell_aidesk PROPERTIES AUTOMOC ON)

add_executable(screw-shell
  main.cpp notepad.cpp calculator.cpp paint.cpp terminal.cpp classic_apps.h ai_service.cpp ai_window.cpp ai_service.h ai_window.h theme_manager.cpp shell_context.cpp app_frame.cpp taskbar.cpp task_view.cpp task_view.h shortcut_manager.cpp shortcut_manager.h run_dialog.cpp run_dialog.h app_switcher.cpp app_switcher.h settings/pages_shortcuts.cpp screw_logo.cpp screw_logo.h flyout.cpp motion_fx.cpp volume_control.cpp system_controls.cpp notification_model.cpp search_engine.cpp clipboard_history.cpp notification_center.cpp start_menu.cpp desktop_view.cpp
  builtin_apps.cpp shell_window.cpp
  settings/settings_components.cpp settings/settings_catalog.cpp settings/settings_sysinfo.cpp settings/settings_storage.cpp settings/pages_system.cpp settings/pages_personalization.cpp settings/pages_display.cpp ui/fluent.cpp settings/pages_apps.cpp settings/pages_developer.cpp
  settings/pages_drives.cpp
  settings/pages_phase5.cpp
  settings/phase5.cpp
  settings/phase5.h settings/drives.cpp settings/drives.h settings/dev_tools.cpp settings/pages_time_language.cpp settings/time_control.cpp settings/accounts_info.cpp settings/app_entries.cpp settings/autostart.cpp settings/app_uninstall.cpp settings/pages_network.cpp settings/pages_bluetooth.cpp settings/network_control.cpp settings/bluetooth_control.cpp settings/pages_sound.cpp settings/display_control.cpp settings/audio_control.cpp tool_runner.cpp sound_player.cpp settings/settings_window.cpp
  tool_runner.h sound_player.h settings/app_entries.h settings/dev_tools.h settings/autostart.h settings/app_uninstall.h settings/page_helpers.h settings/network_control.h settings/bluetooth_control.h settings/display_control.h settings/audio_control.h settings/settings_components.h settings/settings_catalog.h settings/settings_sysinfo.h settings/settings_storage.h settings/settings_style.h settings/settings_pages.h settings/settings_window.h
  theme_manager.h shell_context.h app_frame.h taskbar.h flyout.h volume_control.h system_controls.h notification_model.h search_engine.h clipboard_history.h notification_center.h start_menu.h shell_style.h pinning.h desktop_view.h shell_window.h app_registry.h builtin_apps.h)
target_link_libraries(screw-shell PRIVATE screw::appicons screw::store_ui screw::desktop screw::explorer_ui screw::control_center_ui screw::appfs screw::motion screw::ai screw::core screw_shell_markup screw_shell_aidesk Qt6::Widgets)
screw_target_warnings(screw-shell)
if(TARGET screw::media_ui)
  target_link_libraries(screw-shell PRIVATE screw::media_ui)
  target_compile_definitions(screw-shell PRIVATE SCREW_HAVE_MEDIA=1)
endif()
install(TARGETS screw-shell RUNTIME DESTINATION bin)
file(GLOB SCREW_SOUND_FILES ${CMAKE_CURRENT_SOURCE_DIR}/sounds/*.oga)
install(FILES ${SCREW_SOUND_FILES} ${CMAKE_CURRENT_SOURCE_DIR}/sounds/LICENSES.md ${CMAKE_CURRENT_SOURCE_DIR}/sounds/UPSTREAM-copyright DESTINATION share/screw/sounds)
# Development builds run from the build tree and find the bundled sounds in the source tree.
target_compile_definitions(screw-shell PRIVATE SCREW_SOUNDS_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/sounds")

