cmake_minimum_required(VERSION 3.24)
project(asciamp LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

# FTXUI is vendored (cloned once into external/ftxui, no network needed after that).
add_subdirectory(external/ftxui)

find_package(PkgConfig REQUIRED)
pkg_check_modules(MPV REQUIRED IMPORTED_TARGET mpv)
pkg_check_modules(TAGLIB REQUIRED IMPORTED_TARGET taglib)
pkg_check_modules(FFTW3F REQUIRED IMPORTED_TARGET fftw3f)
find_package(Threads REQUIRED)

add_executable(asciamp
  src/main.cpp
  src/settings.cpp
  src/core/library.cpp
  src/core/metadata.cpp
  src/core/cover.cpp
  src/core/asciiart.cpp
  src/core/player.cpp
  src/audio/mpv_backend.cpp
  src/audio/spectrum.cpp
  src/ui/app.cpp
  src/ui/widgets.cpp
)

target_include_directories(asciamp PRIVATE
  ${CMAKE_CURRENT_SOURCE_DIR}/src
  ${CMAKE_CURRENT_SOURCE_DIR}/external/stb
)

target_link_libraries(asciamp PRIVATE
  ftxui::ftxui
  PkgConfig::MPV
  PkgConfig::TAGLIB
  PkgConfig::FFTW3F
  Threads::Threads
)

target_compile_options(asciamp PRIVATE -Wall -Wextra)
