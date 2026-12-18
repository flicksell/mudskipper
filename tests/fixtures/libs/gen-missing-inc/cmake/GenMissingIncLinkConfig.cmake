if(NOT TARGET GenMissingIncLink::link)
  add_library(GenMissingIncLink::link INTERFACE IMPORTED)
  set_target_properties(GenMissingIncLink::link PROPERTIES
    INTERFACE_LINK_LIBRARIES "GenNowhere::gen")
endif()
