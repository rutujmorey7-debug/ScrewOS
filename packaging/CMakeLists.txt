add_library(screw_packaging STATIC
  src/manifest.cpp
  src/package.cpp)
add_library(screw::packaging ALIAS screw_packaging)
target_include_directories(screw_packaging PUBLIC include)
target_link_libraries(screw_packaging PUBLIC screw::core)
set_target_properties(screw_packaging PROPERTIES POSITION_INDEPENDENT_CODE ON)
screw_target_warnings(screw_packaging)
