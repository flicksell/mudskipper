# The version, from git
execute_process(COMMAND git describe --tags WORKING_DIRECTORY "${MUD_PROJECT_DIR}" ERROR_QUIET
  OUTPUT_VARIABLE GIT_DESCRIBE_VERSION OUTPUT_STRIP_TRAILING_WHITESPACE)
if(GIT_DESCRIBE_VERSION)
  execute_process(COMMAND git log -1 --format=%cI WORKING_DIRECTORY "${MUD_PROJECT_DIR}"
    OUTPUT_VARIABLE GIT_DATE OUTPUT_STRIP_TRAILING_WHITESPACE)
else()
  set(GIT_DESCRIBE_VERSION "${MUD_PACKAGE_VERSION}+")
endif()
configure_file("${MUD_PROJECT_DIR}/src/timg-version.h.in" "${CMAKE_BINARY_DIR}/version/timg-version.h")
target_include_directories(bin_timg PRIVATE "${CMAKE_BINARY_DIR}/version")
