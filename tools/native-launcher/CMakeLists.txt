# Native player launcher and setup. Work by djultra64.
cmake_minimum_required(VERSION 3.25)
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  project(fnr3_launcher LANGUAGES CXX)
  find_package(Python3 REQUIRED COMPONENTS Interpreter)
endif()

set(crypto "${REXSDK_DIR}/thirdparty/crypto")
set(json_headers "${REXSDK_DIR}/thirdparty/inja/third_party/include")
if(NOT EXISTS "${crypto}/sha256.cpp" OR NOT EXISTS "${json_headers}/nlohmann/json.hpp")
  message(FATAL_ERROR "Set REXSDK_DIR to the pinned SDK with its inja submodule")
endif()

add_library(fnr3_launch_common STATIC common.cpp platform.cpp report.cpp "${crypto}/sha256.cpp")
target_compile_features(fnr3_launch_common PUBLIC cxx_std_20)
target_include_directories(fnr3_launch_common PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}" "${json_headers}" PRIVATE "${crypto}")
if(WIN32)
  target_link_libraries(fnr3_launch_common PUBLIC comdlg32)
endif()

set(launcher_sources main.cpp storage.cpp setup.cpp prepare.cpp)
set(frontend_header "${CMAKE_CURRENT_BINARY_DIR}/frontend_generated.h")
add_custom_command(OUTPUT "${frontend_header}"
  COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_CURRENT_SOURCE_DIR}/frontend_codegen.py" "${frontend_header}"
  DEPENDS frontend_codegen.py "${CMAKE_CURRENT_SOURCE_DIR}/../frontend_overrides.py"
  VERBATIM)
add_executable(fnr3-launcher ${launcher_sources} frontend.cpp glyphs.cpp "${frontend_header}")
target_include_directories(fnr3-launcher PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
target_link_libraries(fnr3-launcher PRIVATE fnr3_launch_common)

option(FNR3_LAUNCHER_TESTS "Build local launcher contract tests with synthetic data" OFF)
if(FNR3_LAUNCHER_TESTS)
  enable_testing()
  set(tests "${CMAKE_CURRENT_SOURCE_DIR}/../../tests")
  add_executable(setup-fixture ${launcher_sources} "${tests}/native_launcher_fixture.cpp")
  add_executable(child-fixture "${tests}/native_launcher_child.cpp")
  add_executable(common-test "${tests}/native_launcher_common.cpp")
  foreach(test_target IN ITEMS setup-fixture child-fixture common-test)
    target_link_libraries(${test_target} PRIVATE fnr3_launch_common)
  endforeach()
  add_executable(report-test "${tests}/native_launcher_report.cpp")
  target_link_libraries(report-test PRIVATE fnr3_launch_common)
  add_test(NAME report COMMAND report-test "${CMAKE_CURRENT_BINARY_DIR}/scratch")
  # The same contract with the path rules of Windows, also when built on Linux.
  add_executable(report-windows-test "${tests}/native_launcher_report.cpp" report.cpp)
  target_compile_definitions(report-windows-test PRIVATE FNR3_TEST_WINDOWS_PATHS)
  target_link_libraries(report-windows-test PRIVATE fnr3_launch_common)
  add_test(NAME report-windows COMMAND report-windows-test "${CMAKE_CURRENT_BINARY_DIR}/scratch/windows")
  add_test(NAME common COMMAND common-test "${CMAKE_CURRENT_BINARY_DIR}/scratch")
  add_test(NAME native-launcher COMMAND "${CMAKE_COMMAND}" -E env
    "FNR3_LAUNCHER_TEST_BIN=$<TARGET_FILE_DIR:setup-fixture>"
    "${Python3_EXECUTABLE}" -B -m unittest discover -s "${tests}" -p "test_native_launcher.py")
endif()
