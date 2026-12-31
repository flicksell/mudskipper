set(root "${MUD_PROJECT_DIR}")
set(gen "${CMAKE_CURRENT_BINARY_DIR}/gen")
find_package(Python3 REQUIRED COMPONENTS Interpreter)
find_program(GIT git REQUIRED)

# config.h, for systems other than Windows
if(NOT WIN32)
  include(CheckIncludeFileCXX)
  include(CheckCXXSymbolExists)
  include(CheckTypeSize)
  foreach(header inttypes.h memory.h stdint.h stdlib.h strings.h string.h sys/stat.h sys/types.h unistd.h utime.h stdbool.h)
    string(MAKE_C_IDENTIFIER "HAVE_${header}" variable)
    string(TOUPPER "${variable}" variable)
    check_include_file_cxx("${header}" ${variable})
  endforeach()
  foreach(symbol memset strcasecmp strchr strdup strerror strtol strtoul)
    string(TOUPPER "HAVE_${symbol}" variable)
    check_cxx_symbol_exists(${symbol} "string.h;strings.h;stdlib.h" ${variable})
  endforeach()
  check_type_size(_Bool _BOOL LANGUAGE C)
  configure_file("${root}/src/config.h.in" "${gen}/config.h" @ONLY)
endif()

# The version with the commit, looked up again in every build
add_custom_target(generate_version_header BYPRODUCTS "${gen}/uncrustify_version.h"
  COMMAND "${CMAKE_COMMAND}" -D "PYTHON_EXECUTABLE=${Python3_EXECUTABLE}" -D "SOURCE_DIR=${root}"
          -D "INPUT=${root}/src/uncrustify_version.h.in" -D "OUTPUT=${gen}/uncrustify_version.h"
          -D "UNCRUSTIFY_VERSION=${MUD_PACKAGE_VERSION}_f" -P "${root}/cmake/GenerateVersionHeader.cmake" VERBATIM)
add_dependencies(bin_uncrustify generate_version_header)

# Sources and headers written by scripts
add_custom_command(OUTPUT "${gen}/token_names.h"
  COMMAND "${CMAKE_COMMAND}" "-Dsrc_file=${root}/src/token_enum.h" "-Ddst_file=${gen}/token_names.h"
          -P "${root}/cmake/GenerateTokenNames.cmake"
  DEPENDS "${root}/src/token_enum.h" "${root}/cmake/GenerateTokenNames.cmake" VERBATIM)
target_sources(bin_uncrustify PRIVATE "${gen}/token_names.h")
function(py_gen output script)
  list(TRANSFORM ARGN PREPEND "${root}/src/" OUTPUT_VARIABLE inputs)
  add_custom_command(OUTPUT "${gen}/${output}"
    COMMAND Python3::Interpreter "${root}/scripts/${script}" "${gen}/${output}" ${inputs}
    DEPENDS ${inputs} "${root}/scripts/${script}" VERBATIM)
  target_sources(bin_uncrustify PRIVATE "${gen}/${output}")
endfunction()
py_gen(punctuator_table.h make_punctuator_table.py symbols_table.h)
py_gen(options.cpp make_options.py options.h options.cpp.in)
py_gen(option_enum.h make_option_enum.py option.h option_enum.h.in)
py_gen(option_enum.cpp make_option_enum.py option.h option_enum.cpp.in)
target_include_directories(bin_uncrustify PRIVATE "${gen}")

target_compile_definitions(bin_uncrustify PRIVATE $<$<CONFIG:Debug>:DEBUG>)
if(MSVC)
  target_sources(bin_uncrustify PRIVATE "${root}/src/uncrustify.rc")
  target_compile_definitions(bin_uncrustify PRIVATE _CRT_SECURE_NO_WARNINGS _CRT_NONSTDC_NO_WARNINGS)
  target_compile_options(bin_uncrustify PRIVATE $<$<COMPILE_LANGUAGE:CXX>:/utf-8>)
endif()

# Tests
foreach(suite c-sharp c cpp d ecma imported java objective-c pawn vala staging)
  add_test(NAME ${suite} COMMAND Python3::Interpreter run_format_tests.py ${suite}
    --executable "$<TARGET_FILE:bin_uncrustify>" -d --git "${GIT}" --result-dir "${CMAKE_CURRENT_BINARY_DIR}"
    WORKING_DIRECTORY "${root}/tests")
endforeach()
add_test(NAME sources_format COMMAND Python3::Interpreter run_sources_tests.py
  --executable "$<TARGET_FILE:bin_uncrustify>" -d --git "${GIT}" --result-dir "${CMAKE_CURRENT_BINARY_DIR}"
  WORKING_DIRECTORY "${root}/tests")
add_test(NAME cli_options COMMAND Python3::Interpreter test_cli_options.py --config "$<CONFIG>"
  --build "$<TARGET_FILE_DIR:bin_uncrustify>" --diff --test "${CMAKE_CURRENT_BINARY_DIR}/cli"
  WORKING_DIRECTORY "${root}/tests/cli")
add_test(NAME sanity COMMAND bin_uncrustify --help)
