if(NOT IX_MAGIC_FIND_VAR STREQUAL "enabled")
    message(FATAL_ERROR "IxFindVars requires IX_MAGIC_FIND_VAR=enabled before find_package")
endif()
include("${CMAKE_CURRENT_LIST_DIR}/IxFindVarsTargets.cmake")
