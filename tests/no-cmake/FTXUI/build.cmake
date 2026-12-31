# Fuzzers, benchmarks and one test that upstream does not build lie among the sources.
file(GLOB_RECURSE leave_out "${MUD_PROJECT_DIR}/src/*_fuzzer.cpp" "${MUD_PROJECT_DIR}/src/*/benchmark_test.cpp"
     "${MUD_PROJECT_DIR}/src/*/app_piped_input_test.cpp")
set_source_files_properties(${leave_out} PROPERTIES HEADER_FILE_ONLY ON)
if(WIN32)
  foreach(target IN LISTS MUD_TARGETS)
    target_compile_definitions(${target} PRIVATE UNICODE _UNICODE)
    target_compile_options(${target} PRIVATE $<$<BOOL:${MSVC}>:/utf-8>)
  endforeach()
endif()
