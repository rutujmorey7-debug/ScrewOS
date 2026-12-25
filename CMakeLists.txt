cmake_minimum_required(VERSION 3.22)

# Single version source for CMake, build-iso.sh and the tests: the VERSION file.
file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" SCREW_VERSION_FILE LIMIT_COUNT 1)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION")

project(ScrewOS
  VERSION ${SCREW_VERSION_FILE}
  DESCRIPTION "SCREW OS - YOUR SYSTEM. YOUR RULES. YOUR OS."
  LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE RelWithDebInfo CACHE STRING "Build type" FORCE)
endif()

option(SCREW_BUILD_GUI "Build Qt 6 applications" ON)
option(SCREW_BUILD_TESTS "Build unit tests" ON)
option(SCREW_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" OFF)

if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
  message(FATAL_ERROR "SCREW OS targets Linux only (found ${CMAKE_SYSTEM_NAME}).")
endif()

# Shared warning policy for all SCREW targets.
function(screw_target_warnings target)
  target_compile_options(${target} PRIVATE
    -Wall -Wextra -Wpedantic -Wshadow -Wnon-virtual-dtor -Wold-style-cast
    -Wcast-align -Woverloaded-virtual)
  if(SCREW_WARNINGS_AS_ERRORS)
    target_compile_options(${target} PRIVATE -Werror)
  endif()
endfunction()

add_subdirectory(core)
add_subdirectory(root-manager)
add_subdirectory(explorer)
add_subdirectory(motion)
add_subdirectory(packaging)
add_subdirectory(program-files)
add_subdirectory(desktop/core)
add_subdirectory(ai)
add_subdirectory(hello/helper)
add_subdirectory(admin/helper)
add_subdirectory(pkgd)

if(SCREW_BUILD_GUI)
  find_package(Qt6 6.2 QUIET COMPONENTS Widgets Test)
  if(NOT Qt6_FOUND)
    message(FATAL_ERROR
      "Qt 6 (Widgets) not found. On Ubuntu/Debian run:\n"
      "  sudo apt install qt6-base-dev qt6-base-dev-tools libgl1-mesa-dev\n"
      "or configure with -DSCREW_BUILD_GUI=OFF to build only the core library.")
  endif()
  add_subdirectory(control-center)
  add_subdirectory(assets/icons)
  add_subdirectory(store/client)
  add_subdirectory(store/app)
  find_package(PkgConfig QUIET)
  if(PkgConfig_FOUND)
    add_subdirectory(media/core)
    add_subdirectory(media/app)
  endif()
  add_subdirectory(explorer/app)
  add_subdirectory(desktop/shell)
  add_subdirectory(browser/screw-browser)  # skipped with a message when Qt WebEngine is not installed
  add_subdirectory(hello/app)
  add_subdirectory(linuxpkg)
  add_subdirectory(wincompat)
endif()

if(SCREW_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif()
