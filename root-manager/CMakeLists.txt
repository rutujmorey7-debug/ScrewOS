include(GNUInstallDirs)

# Where the privileged helper keeps its state. These are compile-time constants on purpose:
# a helper started through pkexec must not take them from caller-controlled arguments or environment.
set(SCREW_BACKUP_DIR "/var/lib/screw/backups" CACHE STRING "Directory for Root Manager file backups")
set(SCREW_AUDIT_LOG "/var/log/screw/audit.jsonl" CACHE STRING "Root Manager audit log file")

# pkexec only runs the exact path named in the polkit policy.
set(SCREW_HELPER_INSTALL_PATH "${CMAKE_INSTALL_FULL_LIBEXECDIR}/screw/screw-root-helper")

add_library(screw_root STATIC
  src/path_policy.cpp
  src/root_operations.cpp
  src/helper_cli.cpp
  src/root_client.cpp)
add_library(screw::root ALIAS screw_root)
target_include_directories(screw_root PUBLIC include)
target_link_libraries(screw_root PUBLIC screw::core)
set_target_properties(screw_root PROPERTIES POSITION_INDEPENDENT_CODE ON)
screw_target_warnings(screw_root)

add_executable(screw-root-helper src/helper_main.cpp)
target_link_libraries(screw-root-helper PRIVATE screw::root)
target_compile_definitions(screw-root-helper PRIVATE
  SCREW_BACKUP_DIR="${SCREW_BACKUP_DIR}"
  SCREW_AUDIT_LOG="${SCREW_AUDIT_LOG}")
screw_target_warnings(screw-root-helper)

configure_file(
  ${PROJECT_SOURCE_DIR}/packages/polkit/org.screwos.root.helper.policy.in
  ${CMAKE_CURRENT_BINARY_DIR}/org.screwos.root.helper.policy
  @ONLY)

install(TARGETS screw-root-helper RUNTIME DESTINATION ${CMAKE_INSTALL_LIBEXECDIR}/screw)
# Distribution packages build with CMAKE_INSTALL_PREFIX=/usr so that polkit finds the policy.
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/org.screwos.root.helper.policy
        DESTINATION ${CMAKE_INSTALL_DATADIR}/polkit-1/actions)
