set(src "${MUD_PROJECT_DIR}/src")

# src/*.cc also matches the files of the other system, and what re2c reads to write lexer.cc and depfile_parser.cc.
set(leave_out depfile_parser.in.cc lexer.in.cc status_test.cc)
if(WIN32)
  list(APPEND leave_out browse.cc jobserver-posix.cc subprocess-posix.cc)
  set_source_files_properties("${src}/getopt.c" PROPERTIES LANGUAGE CXX)
  target_sources(ninja PRIVATE "${src}/getopt.c")
  target_sources(bin_ninja PRIVATE "${MUD_PROJECT_DIR}/windows/ninja.manifest")
  target_sources(test_ninja_test PRIVATE "${MUD_PROJECT_DIR}/windows/ninja.manifest")
else()
  list(APPEND leave_out includes_normalize-win32.cc jobserver-win32.cc minidump-win32.cc msvc_helper-win32.cc
       msvc_helper_main-win32.cc subprocess-win32.cc includes_normalize_test.cc msvc_helper_test.cc)
endif()
list(TRANSFORM leave_out PREPEND "${src}/")
set_source_files_properties(${leave_out} PROPERTIES HEADER_FILE_ONLY ON)

include(CheckCXXSymbolExists)
check_cxx_symbol_exists(ppoll poll.h HAVE_PPOLL)
foreach(target IN LISTS MUD_TARGETS)
  # Without -I src: src/getopt.h would take the place of the system's <getopt.h>.
  set_target_properties(${target} PROPERTIES INCLUDE_DIRECTORIES "")
  if(HAVE_PPOLL)
    target_compile_definitions(${target} PRIVATE USE_PPOLL=1)
  endif()
  if(MSVC)
    target_compile_options(${target} PRIVATE /W4 /wd4100 /wd4706 /wd4702 /GR- /Zc:__cplusplus)
    target_compile_definitions(${target} PRIVATE _CRT_SECURE_NO_WARNINGS _CRT_NONSTDC_NO_DEPRECATE NOMINMAX)
  endif()
  set_target_properties(${target} PROPERTIES INTERPROCEDURAL_OPTIMIZATION_RELEASE ON)
endforeach()

# `ninja -t browse`: the Python script becomes a C string.
if(NOT WIN32)
  set(browse_py "${CMAKE_CURRENT_BINARY_DIR}/build/browse_py.h")
  add_custom_command(OUTPUT "${browse_py}"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/build"
    COMMAND ./inline.sh kBrowsePy < browse.py > "${browse_py}"
    DEPENDS "${src}/browse.py" "${src}/inline.sh" WORKING_DIRECTORY "${src}" VERBATIM)
  target_sources(ninja PRIVATE "${browse_py}")
  target_include_directories(ninja PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
  set_source_files_properties("${src}/browse.cc" PROPERTIES COMPILE_DEFINITIONS "NINJA_PYTHON=\"python\"")
  target_compile_definitions(bin_ninja PRIVATE NINJA_HAVE_BROWSE)
endif()
