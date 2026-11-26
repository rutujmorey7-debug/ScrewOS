set(CMAKE_AUTOMOC ON)

add_executable(screw-control-center
  src/main.cpp
  src/main_window.cpp
  src/main_window.h
  src/motion_dialog.cpp
  src/motion_dialog.h)

target_link_libraries(screw-control-center PRIVATE screw::core screw::motion Qt6::Widgets)
screw_target_warnings(screw-control-center)

install(TARGETS screw-control-center RUNTIME DESTINATION bin)
