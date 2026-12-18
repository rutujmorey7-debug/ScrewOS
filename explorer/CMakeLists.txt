add_library(screw_explorer STATIC
  src/path_utils.cpp
  src/directory_listing.cpp
  src/permission_report.cpp
  src/file_preview.cpp
  src/file_search.cpp
  src/disk_usage.cpp
  src/file_operations.cpp
  src/trash_bin.cpp
  src/zip_archive.cpp)
add_library(screw::explorer ALIAS screw_explorer)
target_include_directories(screw_explorer PUBLIC include)
find_package(ZLIB REQUIRED)
target_link_libraries(screw_explorer PUBLIC screw::core PRIVATE ZLIB::ZLIB)
set_target_properties(screw_explorer PROPERTIES POSITION_INDEPENDENT_CODE ON)
screw_target_warnings(screw_explorer)
