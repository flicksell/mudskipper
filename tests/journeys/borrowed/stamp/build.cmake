find_program(STAMP_GIT_PROGRAM git REQUIRED)
execute_process(COMMAND "${STAMP_GIT_PROGRAM}" --version OUTPUT_VARIABLE version OUTPUT_STRIP_TRAILING_WHITESPACE)
target_compile_definitions(bin_stamp PRIVATE "STAMP_GIT=\"${version}\"")
