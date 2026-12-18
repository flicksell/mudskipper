set(SysLib_FOUND TRUE)
if(NOT TARGET SysLib::SysLib)
  add_library(SysLib::SysLib INTERFACE IMPORTED)
endif()
