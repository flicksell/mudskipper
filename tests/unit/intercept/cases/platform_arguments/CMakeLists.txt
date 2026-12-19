cmake_minimum_required(VERSION 3.28)
project(platform_arguments LANGUAGES NONE)
# ${ROOT} stands for /usr. Arguments that would end a bracket argument, expand or split, were the
# hook to make code or a list of them; the commands must get them as written.
find_file(FOUND_H NAMES "nosuch]==])\nmessage(STATUS \"R INJECTED\")\n_find_file(X [==[x" "]]"
  "]=]" "]===]" [[${NOT_EXPANDED}]] "$<CONFIG>" "x\"y" "C:\\Users\\nobody" "a;b" "" found.h
  PATHS "${ROOT}/include" NO_DEFAULT_PATH DOC [[doc ]==] ${NOT_EXPANDED} $<CONFIG> "q" C:\U ;]])
find_path(FOUND_DIR NAMES "]==]" [[${NOT_EXPANDED}]] found.h PATHS "C:\\Users\\nobody"
  "${ROOT}/include" NO_DEFAULT_PATH NO_CACHE)
find_library(NOSUCH_LIB NAMES "nosuch]==])\nmessage(STATUS \"R INJECTED\")\n_find_library(X [==[x"
  PATHS "${ROOT}/lib" NO_DEFAULT_PATH)
foreach(var IN ITEMS FOUND_H FOUND_DIR NOSUCH_LIB)
  if(${var})
    message(STATUS "R ${var}=found")
  else()
    message(STATUS "R ${var}=not found")
  endif()
endforeach()
if(DEFINED CACHE{FOUND_DIR})
  message(STATUS "R FOUND_DIR is cached")
endif()
get_property(doc CACHE FOUND_H PROPERTY HELPSTRING)
message(STATUS "R doc=${doc}")
