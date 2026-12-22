set(Cached_FOUND ON CACHE BOOL "The status, as FreeRDP's FindOSS.cmake keeps it")
if(NOT Cached_FOUND)
  message(FATAL_ERROR "Cached is not found")
endif()
