add_executable(screw-hello-helper screw_hello_helper.cpp)
screw_target_warnings(screw-hello-helper)
install(TARGETS screw-hello-helper RUNTIME DESTINATION libexec)
