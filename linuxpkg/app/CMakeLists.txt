set(CMAKE_AUTOMOC ON)
set(SHELL_DIR ${CMAKE_SOURCE_DIR}/desktop/shell)
add_executable(screw-pkg-installer main.cpp installer_window.cpp installer_window.h
  ${SHELL_DIR}/settings/dev_tools.cpp ${SHELL_DIR}/settings/app_entries.cpp ${SHELL_DIR}/tool_runner.cpp)
target_include_directories(screw-pkg-installer PRIVATE ${SHELL_DIR})
target_link_libraries(screw-pkg-installer PRIVATE screw_linuxpkg Qt6::Widgets)
screw_target_warnings(screw-pkg-installer)
install(TARGETS screw-pkg-installer RUNTIME DESTINATION bin)
