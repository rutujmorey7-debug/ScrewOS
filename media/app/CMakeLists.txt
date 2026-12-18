# SCREW Media Player: Qt Widgets UI over screw::media_core, playback by Qt Multimedia (GStreamer backend).
find_package(Qt6 6.2 QUIET COMPONENTS Widgets Multimedia MultimediaWidgets DBus)
if (Qt6Widgets_FOUND AND Qt6Multimedia_FOUND AND Qt6MultimediaWidgets_FOUND AND Qt6DBus_FOUND AND TARGET screw::media_core AND TARGET screw::appicons)
  set(CMAKE_AUTOMOC ON)
  add_library(screw_media_ui STATIC media_common.cpp player.cpp items_view.cpp playback_bar.cpp now_playing.cpp pages.cpp mime_defaults.cpp media_window.cpp
              media_common.h player.h items_view.h playback_bar.h now_playing.h pages.h env.h media_window.h mime_defaults.h)
  add_library(screw::media_ui ALIAS screw_media_ui)
  target_include_directories(screw_media_ui PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
  target_link_libraries(screw_media_ui PUBLIC Qt6::Widgets Qt6::Multimedia Qt6::MultimediaWidgets Qt6::DBus screw::media_core screw::appicons)
  set_target_properties(screw_media_ui PROPERTIES POSITION_INDEPENDENT_CODE ON)
  screw_target_warnings(screw_media_ui)

  add_executable(screw-media main.cpp)
  target_link_libraries(screw-media PRIVATE screw::media_ui)
  screw_target_warnings(screw-media)
  install(TARGETS screw-media RUNTIME DESTINATION bin)
  install(FILES ${CMAKE_SOURCE_DIR}/config/rootfs/usr/share/applications/screw-media.desktop DESTINATION share/applications OPTIONAL)
endif()
