cmake_minimum_required(VERSION 3.20)

if(APPLE) # these must be set before project()
  set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "Premiere runs natively on both")
  set(CMAKE_OSX_DEPLOYMENT_TARGET "12.0" CACHE STRING "Oldest supported macOS")
  if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type")
  endif()
endif()

project(PocketMonitor VERSION 0.2.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(APPLE)
  enable_language(OBJCXX)
  set(CMAKE_OBJCXX_STANDARD 17)
  set(CMAKE_OBJCXX_STANDARD_REQUIRED ON)
  add_compile_options($<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>)
elseif(NOT WIN32)
  message(FATAL_ERROR "PocketMonitor targets Windows and macOS only")
endif()
if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
  message(FATAL_ERROR "Premiere Pro is 64-bit only: configure with -A x64")
endif()

# Path to the Adobe Premiere Pro SDK (folder that contains Examples/Headers).
set(PREMIERE_SDK_DIR "${PROJECT_SOURCE_DIR}/sdk" CACHE PATH "Adobe Premiere Pro SDK root")

# Static MSVC runtime so the .prm has no VC++ redistributable dependency.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
if(WIN32)
  add_compile_definitions(WIN32_LEAN_AND_MEAN)
endif()
enable_testing()

# --- Embed web/index.html as a byte array --------------------------------
set(VIEWER_HTML "${PROJECT_SOURCE_DIR}/web/index.html")
set(VIEWER_INC  "${PROJECT_BINARY_DIR}/generated/ViewerPage.inc")
add_custom_command(
  OUTPUT  "${VIEWER_INC}"
  COMMAND ${CMAKE_COMMAND} -DIN=${VIEWER_HTML} -DOUT=${VIEWER_INC} -P "${PROJECT_SOURCE_DIR}/cmake/EmbedFile.cmake"
  DEPENDS "${VIEWER_HTML}" "${PROJECT_SOURCE_DIR}/cmake/EmbedFile.cmake"
  COMMENT "Embedding viewer page")

# --- Streaming core (no Adobe dependency) ---------------------------------
add_library(pmon_core STATIC
  core/src/StreamCore.cpp
  $<IF:$<BOOL:${APPLE}>,core/src/JpegEncoder_mac.mm,core/src/JpegEncoder.cpp>
  "${VIEWER_INC}")
target_include_directories(pmon_core
  PUBLIC  core/include
  PRIVATE core/src "${PROJECT_BINARY_DIR}/generated")
if(APPLE)
  target_compile_options(pmon_core PRIVATE -Wall -Wextra)
  target_link_libraries(pmon_core PUBLIC "-framework Accelerate" "-framework CoreGraphics"
                        "-framework Foundation" "-framework ImageIO" "-framework SystemConfiguration")
else()
  target_compile_definitions(pmon_core PRIVATE UNICODE _UNICODE NOMINMAX)
  target_link_libraries(pmon_core PUBLIC ws2_32 iphlpapi windowscodecs ole32 oleaut32 bcrypt)
endif()
if(MSVC)
  target_compile_options(pmon_core PRIVATE /W4 /permissive-)
endif()

# --- Test source: synthetic frames, no Premiere needed --------------------
add_executable(pmon_testsource test/TestSource.cpp)
target_link_libraries(pmon_testsource PRIVATE pmon_core)
target_compile_definitions(pmon_testsource PRIVATE NOMINMAX)

# --- Premiere Pro Transmit plugin (only when the SDK is present) ----------
if(APPLE)
  include(cmake/MacPlugin.cmake)
elseif(EXISTS "${PREMIERE_SDK_DIR}/Examples/Headers/PrSDKTransmit.h")
  set(SDK_INCLUDES "${PREMIERE_SDK_DIR}/Examples/Headers" "${PREMIERE_SDK_DIR}/Examples/Utils")

  add_library(PocketMonitor MODULE plugin/TransmitPlugin.cpp)
  set_target_properties(PocketMonitor PROPERTIES SUFFIX ".prm" PREFIX "")
  target_include_directories(PocketMonitor PRIVATE ${SDK_INCLUDES})
  target_compile_definitions(PocketMonitor PRIVATE UNICODE _UNICODE PRWIN_ENV)
  target_link_libraries(PocketMonitor PRIVATE pmon_core shell32 user32)
  message(STATUS "Premiere SDK found: building PocketMonitor.prm")

  # Loads the .prm like Premiere does, with fake host suites (no Premiere needed).
  add_executable(pmon_pluginhosttest test/PluginHostTest.cpp)
  target_include_directories(pmon_pluginhosttest PRIVATE ${SDK_INCLUDES})
  target_compile_definitions(pmon_pluginhosttest PRIVATE PRWIN_ENV)
  target_link_libraries(pmon_pluginhosttest PRIVATE ws2_32 iphlpapi)
  add_dependencies(pmon_pluginhosttest PocketMonitor)
  add_test(NAME plugin_host COMMAND pmon_pluginhosttest "$<TARGET_FILE:PocketMonitor>")

  # Ready-to-share package (Release only):
  #   cmake --build build --config Release --target dist
  # -> build/dist/PocketMonitor/ and build/dist/PocketMonitor-<version>.zip
  set(DIST_ROOT "${PROJECT_BINARY_DIR}/dist")
  set(DIST_DIR  "${DIST_ROOT}/PocketMonitor")
  set(DIST_ZIP  "${DIST_ROOT}/PocketMonitor-${PROJECT_VERSION}.zip")
  add_custom_target(dist
    COMMAND ${CMAKE_COMMAND} -DCONFIG=$<CONFIG> -P "${PROJECT_SOURCE_DIR}/cmake/RequireRelease.cmake"
    COMMAND ${CMAKE_COMMAND} -E rm -rf "${DIST_ROOT}"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${DIST_DIR}"
    COMMAND ${CMAKE_COMMAND} -E copy
            "$<TARGET_FILE:PocketMonitor>"
            "${PROJECT_SOURCE_DIR}/scripts/Install.cmd"
            "${PROJECT_SOURCE_DIR}/scripts/Uninstall.cmd"
            "${PROJECT_SOURCE_DIR}/scripts/installer.ps1"
            "${PROJECT_SOURCE_DIR}/scripts/HOW-TO-INSTALL.txt"
            "${PROJECT_SOURCE_DIR}/LICENSE"
            "${DIST_DIR}"
    COMMAND ${CMAKE_COMMAND} -E chdir "${DIST_ROOT}" ${CMAKE_COMMAND} -E tar cf "${DIST_ZIP}" --format=zip PocketMonitor
    COMMAND ${CMAKE_COMMAND} -E echo "Package: ${DIST_ZIP}"
    DEPENDS PocketMonitor
    VERBATIM)
else()
  message(STATUS "Premiere SDK not found at ${PREMIERE_SDK_DIR} - skipping plugin (core + test app only)")
endif()
