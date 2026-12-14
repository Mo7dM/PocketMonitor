cmake_minimum_required(VERSION 3.20)
project(ScreenToPhone VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(NOT WIN32)
  message(FATAL_ERROR "ScreenToPhone currently targets Windows only")
endif()
if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
  message(FATAL_ERROR "Premiere Pro is 64-bit only: configure with -A x64")
endif()

# Path to the Adobe Premiere Pro SDK (folder that contains Examples/Headers).
set(PREMIERE_SDK_DIR "${PROJECT_SOURCE_DIR}/sdk" CACHE PATH "Adobe Premiere Pro SDK root")

# Static MSVC runtime so the .prm has no VC++ redistributable dependency.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
add_compile_definitions(WIN32_LEAN_AND_MEAN)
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
add_library(s2p_core STATIC
  core/src/StreamCore.cpp
  core/src/JpegEncoder.cpp
  "${VIEWER_INC}")
target_include_directories(s2p_core
  PUBLIC  core/include
  PRIVATE core/src "${PROJECT_BINARY_DIR}/generated")
target_compile_definitions(s2p_core PRIVATE UNICODE _UNICODE NOMINMAX)
target_link_libraries(s2p_core PUBLIC ws2_32 iphlpapi windowscodecs ole32 oleaut32 bcrypt)
if(MSVC)
  target_compile_options(s2p_core PRIVATE /W4 /permissive-)
endif()

# --- Test source: synthetic frames, no Premiere needed --------------------
add_executable(s2p_testsource test/TestSource.cpp)
target_link_libraries(s2p_testsource PRIVATE s2p_core)
target_compile_definitions(s2p_testsource PRIVATE NOMINMAX)

# --- Premiere Pro Transmit plugin (only when the SDK is present) ----------
if(EXISTS "${PREMIERE_SDK_DIR}/Examples/Headers/PrSDKTransmit.h")
  set(SDK_INCLUDES "${PREMIERE_SDK_DIR}/Examples/Headers" "${PREMIERE_SDK_DIR}/Examples/Utils")

  add_library(ScreenToPhone MODULE plugin/TransmitPlugin.cpp)
  set_target_properties(ScreenToPhone PROPERTIES SUFFIX ".prm" PREFIX "")
  target_include_directories(ScreenToPhone PRIVATE ${SDK_INCLUDES})
  target_compile_definitions(ScreenToPhone PRIVATE UNICODE _UNICODE PRWIN_ENV)
  target_link_libraries(ScreenToPhone PRIVATE s2p_core shell32 user32)
  message(STATUS "Premiere SDK found: building ScreenToPhone.prm")

  # Loads the .prm like Premiere does, with fake host suites (no Premiere needed).
  add_executable(s2p_pluginhosttest test/PluginHostTest.cpp)
  target_include_directories(s2p_pluginhosttest PRIVATE ${SDK_INCLUDES})
  target_compile_definitions(s2p_pluginhosttest PRIVATE PRWIN_ENV)
  target_link_libraries(s2p_pluginhosttest PRIVATE ws2_32 iphlpapi)
  add_dependencies(s2p_pluginhosttest ScreenToPhone)
  add_test(NAME plugin_host COMMAND s2p_pluginhosttest "$<TARGET_FILE:ScreenToPhone>")

  # Ready-to-share package (Release only):
  #   cmake --build build --config Release --target dist
  # -> build/dist/ScreenToPhone/ and build/dist/ScreenToPhone-<version>.zip
  set(DIST_ROOT "${PROJECT_BINARY_DIR}/dist")
  set(DIST_DIR  "${DIST_ROOT}/ScreenToPhone")
  set(DIST_ZIP  "${DIST_ROOT}/ScreenToPhone-${PROJECT_VERSION}.zip")
  add_custom_target(dist
    COMMAND ${CMAKE_COMMAND} -DCONFIG=$<CONFIG> -P "${PROJECT_SOURCE_DIR}/cmake/RequireRelease.cmake"
    COMMAND ${CMAKE_COMMAND} -E rm -rf "${DIST_ROOT}"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${DIST_DIR}"
    COMMAND ${CMAKE_COMMAND} -E copy
            "$<TARGET_FILE:ScreenToPhone>"
            "${PROJECT_SOURCE_DIR}/scripts/Install.cmd"
            "${PROJECT_SOURCE_DIR}/scripts/Uninstall.cmd"
            "${PROJECT_SOURCE_DIR}/scripts/installer.ps1"
            "${PROJECT_SOURCE_DIR}/scripts/HOW-TO-INSTALL.txt"
            "${PROJECT_SOURCE_DIR}/LICENSE"
            "${DIST_DIR}"
    COMMAND ${CMAKE_COMMAND} -E chdir "${DIST_ROOT}" ${CMAKE_COMMAND} -E tar cf "${DIST_ZIP}" --format=zip ScreenToPhone
    COMMAND ${CMAKE_COMMAND} -E echo "Package: ${DIST_ZIP}"
    DEPENDS ScreenToPhone
    VERBATIM)
else()
  message(STATUS "Premiere SDK not found at ${PREMIERE_SDK_DIR} - skipping plugin (core + test app only)")
endif()
