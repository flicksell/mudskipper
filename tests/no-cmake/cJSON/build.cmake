foreach(target IN LISTS MUD_TESTS)
  # Most tests include cJSON.c itself, so they cannot link all of the library.
  set_target_properties(${target} PROPERTIES LINK_LIBRARIES cjson)
  target_include_directories(${target} PRIVATE "${MUD_PROJECT_DIR}/tests" "${MUD_PROJECT_DIR}/tests/unity/src")
  # They read inputs/ and json-patch-tests/ from the folder they start in.
  string(REGEX REPLACE "^test_" "" test "${target}")
  set_tests_properties(${test} PROPERTIES WORKING_DIRECTORY "${MUD_PROJECT_DIR}/tests")
endforeach()
