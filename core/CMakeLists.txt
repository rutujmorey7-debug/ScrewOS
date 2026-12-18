configure_file(
  ${CMAKE_CURRENT_SOURCE_DIR}/version.h.in
  ${CMAKE_CURRENT_BINARY_DIR}/generated/screw/core/version.h
  @ONLY)

add_library(screw_core STATIC
  logging/logger.cpp
  configuration/config.cpp
  events/event_bus.cpp
  permissions/permissions.cpp
  system/filesystem_monitor.cpp
  system/file_utils.cpp
  system/sha256.cpp
  system/flat_json.cpp
  system/json.cpp
  system/atomic_write.cpp
  system/audit_log.cpp
  system/backup_store.cpp
  system/system_info.cpp
  system/process_monitor.cpp
  system/process_runner.cpp
  system/service_manager.cpp
  system/resource_monitor.cpp)
add_library(screw::core ALIAS screw_core)

target_include_directories(screw_core PUBLIC
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
  $<BUILD_INTERFACE:${CMAKE_CURRENT_BINARY_DIR}/generated>)
target_compile_features(screw_core PUBLIC cxx_std_17)
set_target_properties(screw_core PROPERTIES POSITION_INDEPENDENT_CODE ON)
screw_target_warnings(screw_core)
