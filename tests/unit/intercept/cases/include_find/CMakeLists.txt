cmake_minimum_required(VERSION 3.28)
project(include_find LANGUAGES NONE)
list(PREPEND CMAKE_PREFIX_PATH "${DECOY}")
# As harfbuzz loads FreeType: the Find module itself, not find_package.
include(FindFreetype)
message(STATUS "R FREETYPE_FOUND=${FREETYPE_FOUND}")
message(STATUS "R FREETYPE_INCLUDE_DIRS=${FREETYPE_INCLUDE_DIRS}")
message(STATUS "R FREETYPE_LIBRARIES=${FREETYPE_LIBRARIES}")
if(TARGET Freetype::Freetype)
  message(STATUS "R target=yes")
endif()
# The helpers CMake ships under Find names are its own.
include(FindPackageHandleStandardArgs)
if(COMMAND find_package_handle_standard_args)
  message(STATUS "R helper=yes")
endif()
# An allowlisted name loads CMake's module, with the commands it defines.
include(FindPkgConfig)
if(COMMAND pkg_check_modules)
  message(STATUS "R pkg-config module=yes")
endif()
# The module of an allowlisted name that does not say whether it found anything (CMake's FindPike,
# which says so in newer versions) ran, and that ends the lookup. Included later, the module is
# looked up again.
find_package(Pike)
message(STATUS "R PIKE_FOUND=${PIKE_FOUND}")
if(NOT DEFINED Pike_FOUND AND NOT DEFINED PIKE_FOUND)
  message(STATUS "R Pike says nothing")
endif()
include(FindPike)
message(STATUS "R PIKE_FOUND after include=${PIKE_FOUND}")
# One that says it did not: CMake goes on with its own search, which reaches the hook's folder and
# ends there.
find_package(Icotool)
include(FindIcotool)
