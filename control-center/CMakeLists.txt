set(CMAKE_AUTOMOC ON)
add_library(screw_control_center_ui STATIC
  src/main_window.cpp src/main_window.h src/motion_dialog.cpp src/motion_dialog.h)
add_library(screw::control_center_ui ALIAS screw_control_center_ui)
target_include_directories(screw_control_center_ui PUBLIC src)
target_link_libraries(screw_control_center_ui PUBLIC screw::core screw::motion Qt6::Widgets)
screw_target_warnings(screw_control_center_ui)

add_executable(screw-control-center src/main.cpp)
target_link_libraries(screw-control-center PRIVATE screw::control_center_ui)
screw_target_warnings(screw-control-center)

install(TARGETS screw-control-center RUNTIME DESTINATION bin)
