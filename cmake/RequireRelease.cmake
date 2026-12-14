# Usage: cmake -DCONFIG=<config> -P RequireRelease.cmake
# Stops packaging of Debug builds (they need the debug runtime and are slow).
if(NOT CONFIG STREQUAL "Release")
  message(FATAL_ERROR "Package only Release builds: cmake --build build --config Release --target dist")
endif()
