if(NOT TARGET SplitExtras::extras)
  add_library(SplitExtras::extras INTERFACE IMPORTED)
endif()
set(SplitExtras_FOUND TRUE)
