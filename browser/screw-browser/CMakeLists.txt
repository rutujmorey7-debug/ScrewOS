cmake_minimum_required(VERSION 3.16)
if(NOT PROJECT_NAME)
  project(screw-browser VERSION 0.1.0 LANGUAGES CXX)
  set(SCREWB_STANDALONE ON)
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

find_package(Qt6 6.2 QUIET COMPONENTS Widgets Network Sql Svg WebEngineWidgets Test)
if(NOT Qt6_FOUND OR NOT TARGET Qt6::WebEngineWidgets)
  message(STATUS "SCREW Browser: Qt6 WebEngine Widgets not found; skipping (apt install qt6-webengine-dev qt6-svg-dev)")
  return()
endif()

set(SCREWB_VERSION "0.1.0")
set(SCREWB_SOURCES
  src/urlutil.cpp src/settings.cpp src/database.cpp src/newsfeed.cpp src/theme.cpp
  src/downloads.cpp src/kryscheme.cpp src/webview.cpp src/browserwindow.cpp src/app.cpp)

add_library(screwb_core OBJECT ${SCREWB_SOURCES} resources/screwb.qrc)
target_include_directories(screwb_core PUBLIC src)
target_compile_definitions(screwb_core PUBLIC SCREW_BROWSER_VERSION="${SCREWB_VERSION}")
target_link_libraries(screwb_core PUBLIC Qt6::Widgets Qt6::Network Qt6::Sql Qt6::Svg Qt6::WebEngineWidgets)
target_compile_options(screwb_core PRIVATE -Wall -Wextra)
if(SCREW_WARNINGS_AS_ERRORS)
  target_compile_options(screwb_core PRIVATE -Werror)
endif()

add_executable(screw-browser src/main.cpp)
target_link_libraries(screw-browser PRIVATE screwb_core)
target_compile_options(screw-browser PRIVATE -Wall -Wextra)

include(GNUInstallDirs)
install(TARGETS screw-browser RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES data/org.screwos.browser.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES resources/logo.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps RENAME screw-browser.svg)

if(SCREW_BUILD_TESTS OR (SCREWB_STANDALONE AND NOT SCREWB_STANDALONE_INSTALL))
  enable_testing()
  add_subdirectory(tests)
endif()
