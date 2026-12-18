add_library(screw_appfs STATIC
  src/safe_fs.cpp
  src/protection.cpp
  src/records.cpp
  src/core_impl.cpp
  src/install_ops.cpp
  src/backup_ops.cpp
  src/integrity.cpp
  src/launch.cpp)
add_library(screw::appfs ALIAS screw_appfs)
target_include_directories(screw_appfs PUBLIC include)
target_link_libraries(screw_appfs PUBLIC screw::core screw::packaging)
set_target_properties(screw_appfs PROPERTIES POSITION_INDEPENDENT_CODE ON)
screw_target_warnings(screw_appfs)

add_executable(screw-appfs cli/main.cpp)
target_link_libraries(screw-appfs PRIVATE screw::appfs)
screw_target_warnings(screw-appfs)
install(TARGETS screw-appfs RUNTIME DESTINATION bin)
