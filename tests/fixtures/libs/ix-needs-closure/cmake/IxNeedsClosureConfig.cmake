# Deliberately omits find_dependency(IxBase): requires closure to be loaded first.
if(NOT TARGET IxBase::ix-base)
    message(FATAL_ERROR "IxNeedsClosureConfig requires IxBase::ix-base to be loaded before IxNeedsClosure")
endif()
include("${CMAKE_CURRENT_LIST_DIR}/IxNeedsClosureTargets.cmake")
