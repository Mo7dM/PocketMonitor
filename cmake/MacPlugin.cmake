# macOS half of CMakeLists.txt: tests, PocketMonitor.bundle and its installer.

# Streams the test pattern and checks the server like a phone would (no SDK needed).
find_package(Python3 COMPONENTS Interpreter)
if(Python3_FOUND)
  add_test(NAME stream COMMAND Python3::Interpreter "${PROJECT_SOURCE_DIR}/test/stream_test.py"
           $<TARGET_FILE:pmon_testsource>)
  set_tests_properties(stream PROPERTIES TIMEOUT 60)
endif()

if(NOT EXISTS "${PREMIERE_SDK_DIR}/Examples/Headers/PrSDKTransmit.h")
  message(STATUS "Premiere SDK not found at ${PREMIERE_SDK_DIR} - skipping plugin (core + test app only)")
  return()
endif()
message(STATUS "Premiere SDK found: building PocketMonitor.bundle")
set(SDK_INCLUDES "${PREMIERE_SDK_DIR}/Examples/Headers" "${PREMIERE_SDK_DIR}/Examples/Utils")

add_library(PocketMonitor MODULE plugin/TransmitPlugin.cpp plugin/SetupDialogMac.mm)
target_include_directories(PocketMonitor SYSTEM PRIVATE ${SDK_INCLUDES})
target_compile_definitions(PocketMonitor PRIVATE PRMAC_ENV)
target_link_libraries(PocketMonitor PRIVATE pmon_core "-framework Cocoa")
set_target_properties(PocketMonitor PROPERTIES
  BUNDLE TRUE
  BUNDLE_EXTENSION bundle
  MACOSX_BUNDLE_INFO_PLIST "${PROJECT_SOURCE_DIR}/cmake/MacBundleInfo.plist.in"
  MACOSX_BUNDLE_BUNDLE_NAME PocketMonitor
  MACOSX_BUNDLE_GUI_IDENTIFIER io.github.mo7dm.pocketmonitor
  MACOSX_BUNDLE_BUNDLE_VERSION ${PROJECT_VERSION}
  MACOSX_BUNDLE_SHORT_VERSION_STRING ${PROJECT_VERSION})

# Loads the bundle like Premiere does, with fake host suites (no Premiere needed).
add_executable(pmon_pluginhosttest test/PluginHostTest.cpp)
target_include_directories(pmon_pluginhosttest SYSTEM PRIVATE ${SDK_INCLUDES})
target_compile_definitions(pmon_pluginhosttest PRIVATE PRMAC_ENV)
add_dependencies(pmon_pluginhosttest PocketMonitor)
add_test(NAME plugin_host COMMAND pmon_pluginhosttest "$<TARGET_FILE:PocketMonitor>")

# Ready-to-share package:  cmake --build build --target dist
# -> build/dist/PocketMonitor-<version>-mac.zip
add_custom_target(dist
  COMMAND ${CMAKE_COMMAND} -DCONFIG=$<CONFIG> -P "${PROJECT_SOURCE_DIR}/cmake/RequireRelease.cmake"
  COMMAND "${PROJECT_SOURCE_DIR}/scripts/mac/package.sh"
          "$<TARGET_BUNDLE_DIR:PocketMonitor>" "${PROJECT_VERSION}" "${PROJECT_BINARY_DIR}/dist"
  DEPENDS PocketMonitor
  VERBATIM)
