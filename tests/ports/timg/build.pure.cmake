# The version and its date, from git
execute_process(COMMAND git describe --tags --always WORKING_DIRECTORY "${MUD_PROJECT_DIR}"
  OUTPUT_VARIABLE GIT_DESCRIBE_VERSION OUTPUT_STRIP_TRAILING_WHITESPACE)
execute_process(COMMAND git log -n1 --format=%cd --date=iso8601 WORKING_DIRECTORY "${MUD_PROJECT_DIR}"
  OUTPUT_VARIABLE GIT_DATE OUTPUT_STRIP_TRAILING_WHITESPACE)
configure_file("${MUD_PROJECT_DIR}/src/timg-version.h.in" "${CMAKE_BINARY_DIR}/version/timg-version.h")
target_include_directories(bin_timg PRIVATE "${CMAKE_BINARY_DIR}/version")
