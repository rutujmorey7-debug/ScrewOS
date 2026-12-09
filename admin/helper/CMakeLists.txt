add_executable(screw-admin-helper screw_admin_helper.cpp)
screw_target_warnings(screw-admin-helper)
install(TARGETS screw-admin-helper RUNTIME DESTINATION libexec)
