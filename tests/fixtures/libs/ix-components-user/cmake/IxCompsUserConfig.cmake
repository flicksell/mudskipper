# Deliberately omits find_dependency(IxComps): the hook loads what the entry was built against,
# and must ask IxComps for its components to do so.
if(NOT TARGET IxComps::Extra)
  message(FATAL_ERROR "IxCompsUserConfig requires IxComps::Extra to be loaded first")
endif()
include("${CMAKE_CURRENT_LIST_DIR}/IxCompsUserTargets.cmake")
