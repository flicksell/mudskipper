add_library(Barb::barb INTERFACE IMPORTED)
set_target_properties(Barb::barb PROPERTIES INTERFACE_INCLUDE_DIRECTORIES "${DECOY}/include")
