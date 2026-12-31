target_include_directories(test_yaml-cpp-tests PRIVATE "${MUD_PROJECT_DIR}/test" "${MUD_PROJECT_DIR}/test/integration")
set_target_properties(test_yaml-cpp-tests PROPERTIES CXX_STANDARD 17)
