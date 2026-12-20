# An alias made in a directory is seen where the target it names is.
find_package(delta)
if(TARGET Delta::Delta)
  message(STATUS "R sub sees Delta::Delta")
endif()
