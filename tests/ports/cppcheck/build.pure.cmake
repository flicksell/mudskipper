target_compile_definitions(cppcheck PUBLIC $<$<AND:$<CONFIG:Debug>,$<PLATFORM_ID:Linux>>:_GLIBCXX_DEBUG>
  $<$<AND:$<CONFIG:Debug>,$<PLATFORM_ID:Windows>>:DEBUG>)
file(GLOB others "${MUD_PROJECT_DIR}/cli/*.cpp" "${MUD_PROJECT_DIR}/frontend/*.cpp" "${MUD_PROJECT_DIR}/externals/*/*.cpp")
set_source_files_properties(${others} PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_precompile_headers(cppcheck PRIVATE "${MUD_PROJECT_DIR}/lib/precompiled.h")
target_precompile_headers(test_testrunner PRIVATE "${MUD_PROJECT_DIR}/test/precompiled.h")
if(MSVC)
  target_link_options(cppcheck PUBLIC /STACK:8000000)
else()
  target_link_options(cppcheck PUBLIC -rdynamic)
endif()

# A release build compiles lib/*.cpp as a script rewrites them.
if(MUD_PROFILE STREQUAL "release")
  find_package(Python3 REQUIRED COMPONENTS Interpreter)
  file(GLOB sources "${MUD_PROJECT_DIR}/lib/*.cpp")
  set_source_files_properties(${sources} PROPERTIES HEADER_FILE_ONLY ON)
  foreach(source IN LISTS sources)
    cmake_path(GET source FILENAME name)
    set(written "${CMAKE_BINARY_DIR}/matched/mc_${name}")
    add_custom_command(OUTPUT "${written}" DEPENDS "${source}" "${MUD_PROJECT_DIR}/tools/matchcompiler.py"
      COMMAND Python3::Interpreter "${MUD_PROJECT_DIR}/tools/matchcompiler.py" "--read-dir=${MUD_PROJECT_DIR}/lib"
              "--write-dir=${CMAKE_BINARY_DIR}/matched" --prefix=mc_ --line ${name} VERBATIM)
    target_sources(cppcheck PRIVATE "${written}")
  endforeach()
endif()

# The libraries of cfg/, each against a file that uses it
file(GLOB files "${MUD_PROJECT_DIR}/test/cfg/*.c" "${MUD_PROJECT_DIR}/test/cfg/*.cpp")
list(FILTER files EXCLUDE REGEX microsoft_gsl)
foreach(file IN LISTS files)
  cmake_path(GET file STEM library)
  cmake_path(GET file FILENAME name)
  string(MAKE_C_IDENTIFIER "${name}" test)
  set(platforms unix64)
  if(library STREQUAL "gnu")
    set(library posix,gnu)
  elseif(library STREQUAL "kde")
    set(library qt,kde)
  elseif(library STREQUAL "windows")
    set(platforms win32A win32W win64)
  endif()
  foreach(platform IN LISTS platforms)
    add_test(NAME cfg-${test}-${platform} COMMAND bin_cppcheck --library=${library} --check-library --check-level=exhaustive
      --platform=${platform} --enable=style,information --inconclusive --force --error-exitcode=1 --inline-suppr
      --debug-warnings --suppress=checkersReport "${file}")
  endforeach()
endforeach()
