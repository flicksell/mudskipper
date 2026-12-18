set(CMathX_FOUND TRUE)
if(NOT TARGET CMathX::CMathX)
  add_library(CMathX::CMathX INTERFACE IMPORTED)
endif()
