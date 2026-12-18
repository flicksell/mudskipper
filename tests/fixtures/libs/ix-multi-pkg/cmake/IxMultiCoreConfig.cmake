include("${CMAKE_CURRENT_LIST_DIR}/IxMultiCoreTargets.cmake")
if(NOT TARGET IxMultiCore::IxMultiCore)
    add_library(IxMultiCore::IxMultiCore ALIAS IxMultiCore::core_impl)
endif()
