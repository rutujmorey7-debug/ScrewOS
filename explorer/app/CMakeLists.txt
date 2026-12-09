set(CMAKE_AUTOMOC ON)
# The window is a library so the desktop shell can host it; screw-explorer is a thin executable.
add_library(screw_explorer_ui STATIC ../../desktop/shell/settings/app_entries.cpp ../../desktop/shell/settings/app_entries.h explorer_window.cpp explorer_window.h directory_model.cpp directory_model.h)
add_library(screw::explorer_ui ALIAS screw_explorer_ui)
target_include_directories(screw_explorer_ui PUBLIC . PRIVATE ../../desktop/shell)
target_link_libraries(screw_explorer_ui PUBLIC screw::explorer screw::appfs screw::core Qt6::Widgets)
screw_target_warnings(screw_explorer_ui)

add_executable(screw-explorer main.cpp)
target_link_libraries(screw-explorer PRIVATE screw::explorer_ui)
screw_target_warnings(screw-explorer)
install(TARGETS screw-explorer RUNTIME DESTINATION bin)
