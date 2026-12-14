cmake_minimum_required(VERSION 3.20)
project(ScreenToPhone LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(NOT WIN32)
  message(FATAL_ERROR "ScreenToPhone currently targets Windows only")
endif()

# Path to the Adobe Premiere Pro SDK (folder that contains Examples/Headers).
set(PREMIERE_SDK_DIR "${CMAKE_SOURCE_DIR}/sdk" CACHE PATH "Adobe Premiere Pro SDK root")

# Static MSVC runtime so the .prm has no VC++ redistributable dependency.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
add_compile_definitions(WIN32_LEAN_AND_MEAN)

# --- Embed web/index.html as a byte array --------------------------------
set(VIEWER_HTML "${CMAKE_SOURCE_DIR}/web/index.html")
set(VIEWER_INC  "${CMAKE_BINARY_DIR}/generated/ViewerPage.inc")
add_custom_command(
  OUTPUT  "${VIEWER_INC}"
  COMMAND ${CMAKE_COMMAND} -DIN=${VIEWER_HTML} -DOUT=${VIEWER_INC} -P "${CMAKE_SOURCE_DIR}/cmake/EmbedFile.cmake"
  DEPENDS "${VIEWER_HTML}" "${CMAKE_SOURCE_DIR}/cmake/EmbedFile.cmake"
  COMMENT "Embedding viewer page")

# --- Streaming core (no Adobe dependency) ---------------------------------
add_library(s2p_core STATIC
  core/src/StreamCore.cpp
  core/src/JpegEncoder.cpp
  "${VIEWER_INC}")
target_include_directories(s2p_core
  PUBLIC  core/include
  PRIVATE core/src "${CMAKE_BINARY_DIR}/generated")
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
  add_library(ScreenToPhone MODULE plugin/TransmitPlugin.cpp)
  set_target_properties(ScreenToPhone PROPERTIES SUFFIX ".prm" PREFIX "")
  target_include_directories(ScreenToPhone PRIVATE
    "${PREMIERE_SDK_DIR}/Examples/Headers"
    "${PREMIERE_SDK_DIR}/Examples/Utils")
  target_compile_definitions(ScreenToPhone PRIVATE UNICODE _UNICODE PRWIN_ENV)
  target_link_libraries(ScreenToPhone PRIVATE s2p_core shell32 user32)
  message(STATUS "Premiere SDK found: building ScreenToPhone.prm")

  # Ready-to-share package: dist/ScreenToPhone/ (double-click Install.cmd) + zip.
  set(DIST_DIR "${CMAKE_SOURCE_DIR}/dist/ScreenToPhone")
  file(MAKE_DIRECTORY "${DIST_DIR}")
  add_custom_command(TARGET ScreenToPhone POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory "${DIST_DIR}"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "$<TARGET_FILE:ScreenToPhone>"
            "${CMAKE_SOURCE_DIR}/scripts/Install.cmd"
            "${CMAKE_SOURCE_DIR}/scripts/Uninstall.cmd"
            "${CMAKE_SOURCE_DIR}/scripts/installer.ps1"
            "${CMAKE_SOURCE_DIR}/scripts/HOW-TO-INSTALL.txt"
            "${DIST_DIR}"
    COMMAND ${CMAKE_COMMAND} -E tar cf "${CMAKE_SOURCE_DIR}/dist/ScreenToPhone.zip" --format=zip ScreenToPhone
    WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}/dist"
    COMMENT "Packaging dist/ScreenToPhone.zip")
else()
  message(STATUS "Premiere SDK not found at ${PREMIERE_SDK_DIR} - skipping plugin (core + test app only)")
endif()
