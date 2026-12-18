set(CMAKE_AUTOMOC ON)
set(SHELL_DIR ${CMAKE_SOURCE_DIR}/desktop/shell)
add_executable(screw-wincompat main.cpp common.cpp common.h open_window.cpp open_window.h center_window.cpp center_window.h
  ${SHELL_DIR}/settings/dev_tools.cpp ${SHELL_DIR}/settings/app_entries.cpp ${SHELL_DIR}/tool_runner.cpp)
target_include_directories(screw-wincompat PRIVATE ${SHELL_DIR} ${CMAKE_SOURCE_DIR}/wincompat)
target_link_libraries(screw-wincompat PRIVATE screw_wincompat Qt6::Widgets)
screw_target_warnings(screw-wincompat)
install(TARGETS screw-wincompat RUNTIME DESTINATION bin)
