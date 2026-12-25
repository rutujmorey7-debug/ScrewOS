# SCREW PLAY STORE: native Qt Widgets UI over screw::store_core.
find_package(Qt6 6.2 QUIET COMPONENTS Widgets Network)
if (Qt6Widgets_FOUND AND TARGET screw::store_core)
  set(CMAKE_AUTOMOC ON)
  add_library(screw_store_ui STATIC store_common.cpp app_grid.cpp pages_catalog.cpp pages_details.cpp pages_library.cpp
              pages_settings.cpp pages_developer.cpp pages_admin.cpp store_window.cpp
              pages.h app_grid.h store_common.h store_window.h)
  add_library(screw::store_ui ALIAS screw_store_ui)
  target_include_directories(screw_store_ui PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
  target_link_libraries(screw_store_ui PUBLIC Qt6::Widgets Qt6::Network screw::store_core screw::appicons screw::appfs screw::packaging screw::core)
  if (TARGET screw::pkg_client)
    target_sources(screw_store_ui PRIVATE pages_apt.cpp pages_apt.h)
    target_link_libraries(screw_store_ui PUBLIC screw::pkg_client screw::pkg_core)
    target_compile_definitions(screw_store_ui PUBLIC SCREW_HAVE_APT_STORE=1)
  endif()
  set_target_properties(screw_store_ui PROPERTIES POSITION_INDEPENDENT_CODE ON)
  screw_target_warnings(screw_store_ui)

  add_executable(screw-store main.cpp)
  target_link_libraries(screw-store PRIVATE screw::store_ui)
  screw_target_warnings(screw-store)
  install(TARGETS screw-store RUNTIME DESTINATION bin)
endif()
