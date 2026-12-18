# Minimal provider used only to answer question 2: which ways of saying "not found" work.
# MODE selects the technique under test.
cmake_policy(PUSH)
cmake_policy(VERSION 3.24)
macro(q2_provider method dep_name)
  message(STATUS "[provider] ${method} ${dep_name} args=[${ARGN}] disabled_before=[${CMAKE_DISABLE_FIND_PACKAGE_${dep_name}}]")
  if("${Q2_MODE}" STREQUAL "disable")
    set(CMAKE_DISABLE_FIND_PACKAGE_${dep_name} TRUE)
  elseif("${Q2_MODE}" STREQUAL "found_false")
    set(${dep_name}_FOUND FALSE)
  elseif("${Q2_MODE}" STREQUAL "bypass_nodefault")
    # Config-only search with every default location switched off.
    find_package(${dep_name} BYPASS_PROVIDER QUIET CONFIG NO_DEFAULT_PATH)
  elseif("${Q2_MODE}" MATCHES "^stub")
    # stub_module: a stub Find<Name>.cmake on CMAKE_MODULE_PATH.
    # stub_config: a stub <Name>Config.cmake in CMAKE_FIND_PACKAGE_REDIRECTS_DIR.
    # stub: both.
    if(NOT "${Q2_MODE}" STREQUAL "stub_config")
      file(WRITE "${CMAKE_BINARY_DIR}/mud-stubs/Find${dep_name}.cmake"
        "set(${dep_name}_FOUND FALSE)\nif(${dep_name}_FIND_REQUIRED)\n  message(FATAL_ERROR \"mud: required package ${dep_name} is not declared\")\nendif()\n")
      list(REMOVE_ITEM CMAKE_MODULE_PATH "${CMAKE_BINARY_DIR}/mud-stubs")
      list(PREPEND CMAKE_MODULE_PATH "${CMAKE_BINARY_DIR}/mud-stubs")
    endif()
    if(NOT "${Q2_MODE}" STREQUAL "stub_module")
      file(WRITE "${CMAKE_FIND_PACKAGE_REDIRECTS_DIR}/${dep_name}Config.cmake"
        "set(${dep_name}_FOUND FALSE)\nset(${dep_name}_NOT_FOUND_MESSAGE \"mud: package ${dep_name} is not declared\")\n")
      file(WRITE "${CMAKE_FIND_PACKAGE_REDIRECTS_DIR}/${dep_name}ConfigVersion.cmake"
        "set(PACKAGE_VERSION \"\${PACKAGE_FIND_VERSION}\")\nset(PACKAGE_VERSION_COMPATIBLE TRUE)\n")
    endif()
  elseif("${Q2_MODE}" STREQUAL "none")
  endif()
endmacro()
cmake_language(SET_DEPENDENCY_PROVIDER q2_provider SUPPORTED_METHODS FIND_PACKAGE)
cmake_policy(POP)
