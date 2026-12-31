set(root "${MUD_PROJECT_DIR}")
set(gen "${CMAKE_CURRENT_BINARY_DIR}/gen")

# Sources of the other system
if(WIN32)
  set(leave_out src/ccache/signalhandler.cpp src/ccache/util/unixsocketclient.cpp unittest/test_storage_remote_helper.cpp)
  target_sources(ccache PRIVATE "${root}/src/third_party/win32-compat/win32/mktemp.c")
  if(MSVC)
    target_sources(ccache PRIVATE "${root}/src/third_party/win32-compat/win32/getopt.c")
    target_compile_definitions(ccache PUBLIC STATIC_GETOPT)
  endif()
  target_link_libraries(ccache PUBLIC psapi ws2_32)
else()
  set(leave_out src/ccache/util/winnamedpipeclient.cpp unittest/test_bsdmkstemp.cpp unittest/test_util_error.cpp)
endif()
list(TRANSFORM leave_out PREPEND "${root}/")
set_source_files_properties(${leave_out} PROPERTIES HEADER_FILE_ONLY ON)

# The version, from git
execute_process(COMMAND git describe --tags --abbrev=8 --always WORKING_DIRECTORY "${root}"
  OUTPUT_VARIABLE CCACHE_VERSION OUTPUT_STRIP_TRAILING_WHITESPACE)
configure_file("${root}/cmake/version.cpp.in" "${gen}/version.cpp" @ONLY)
target_sources(ccache PRIVATE "${gen}/version.cpp")
if(WIN32)
  string(REPLACE "." "," CCACHE_RCVERSION "${MUD_PACKAGE_VERSION},0")
  configure_file("${root}/cmake/version.rc.in" "${gen}/version.rc" @ONLY)
  configure_file("${root}/cmake/ccache.exe.manifest.in" "${gen}/ccache.exe.manifest" @ONLY)
  target_sources(bin_ccache PRIVATE "${gen}/version.rc")
  target_link_options(bin_ccache PRIVATE $<$<BOOL:${MSVC}>:/MANIFEST:NO>)
endif()

# config.h: the project's own checks, which find their files from CMAKE_SOURCE_DIR and write to CMAKE_BINARY_DIR
include(GNUInstallDirs)
set(CMAKE_SOURCE_DIR "${root}")
set(CMAKE_BINARY_DIR "${gen}")
include("${root}/cmake/GenerateConfigurationFile.cmake")

foreach(target IN LISTS MUD_TARGETS)
  target_include_directories(${target} PRIVATE "${gen}")
  if(MSVC)
    target_compile_options(${target} PRIVATE $<$<COMPILE_LANGUAGE:C,CXX>:/FI${gen}/config.h> /Zc:preprocessor
      $<$<COMPILE_LANGUAGE:C,CXX>:/utf-8> $<$<COMPILE_LANGUAGE:CXX>:/Zc:__cplusplus>)
  else()
    target_compile_options(${target} PRIVATE -include "${gen}/config.h")
  endif()
  if(WIN32)
    target_compile_definitions(${target} PRIVATE WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS _CRT_NONSTDC_NO_WARNINGS)
  endif()
  target_compile_definitions(${target} PRIVATE $<$<CONFIG:Debug>:_GLIBCXX_ASSERTIONS>)
endforeach()

# The unit tests refuse to start in the project's folder.
set_tests_properties(unittest PROPERTIES WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}")

# The end-to-end tests, a shell script for each
file(GLOB suites CONFIGURE_DEPENDS "${root}/test/suites/*.bash")
foreach(file IN LISTS suites)
  cmake_path(GET file STEM LAST_ONLY suite)
  add_test(NAME test.${suite} COMMAND bash "${root}/test/run" ${suite} WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}")
  set_tests_properties(test.${suite} PROPERTIES SKIP_RETURN_CODE 125 ENVIRONMENT
    "CCACHE=$<TARGET_FILE:bin_ccache>;STORAGE_TEST_HELPER=$<TARGET_FILE:bin_ccache-storage-test>;STORAGE_TEST_CLIENT=$<TARGET_FILE:bin_storage-test-client>;EXIT_IF_SKIPPED=true")
endforeach()
