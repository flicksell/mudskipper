set(HelperTool_FOUND TRUE)
if(NOT TARGET HelperTool::HelperTool)
  add_library(HelperTool::HelperTool INTERFACE IMPORTED)
endif()
