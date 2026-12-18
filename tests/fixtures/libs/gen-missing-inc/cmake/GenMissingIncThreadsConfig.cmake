if(NOT TARGET GenMissingIncThreads::threads)
  add_library(GenMissingIncThreads::threads INTERFACE IMPORTED)
  set_target_properties(GenMissingIncThreads::threads PROPERTIES
    INTERFACE_LINK_LIBRARIES "\$<LINK_ONLY:Threads::Threads>")
endif()
