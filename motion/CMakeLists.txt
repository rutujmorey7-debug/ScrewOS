add_library(screw_motion STATIC
  src/easing.cpp
  src/spring.cpp
  src/motion_settings.cpp
  src/tween.cpp
  src/dock_math.cpp)
add_library(screw::motion ALIAS screw_motion)
target_include_directories(screw_motion PUBLIC include)
target_link_libraries(screw_motion PUBLIC screw::core)
set_target_properties(screw_motion PROPERTIES POSITION_INDEPENDENT_CODE ON)
screw_target_warnings(screw_motion)
