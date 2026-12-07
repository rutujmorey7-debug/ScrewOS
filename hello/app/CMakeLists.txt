set(CMAKE_AUTOMOC ON)
set(SHELL_DIR ${CMAKE_SOURCE_DIR}/desktop/shell)
add_executable(screw-hello main.cpp wizard.cpp widgets.cpp wizard.h widgets.h
  ${SHELL_DIR}/system_controls.cpp ${SHELL_DIR}/tool_runner.cpp)
target_link_libraries(screw-hello PRIVATE Qt6::Widgets)
screw_target_warnings(screw-hello)
install(TARGETS screw-hello RUNTIME DESTINATION bin)
