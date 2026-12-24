cmake_minimum_required(VERSION ${MIN})
project(find_preset LANGUAGES NONE)
# Finds whose result variable the project has set itself: what plain CMake prints is right.
set(here PATHS "${CMAKE_CURRENT_SOURCE_DIR}/inc" NO_DEFAULT_PATH)

set(HEADER "HEADER-NOTFOUND")
find_path(HEADER one.h ${here})
message(STATUS "R path=${HEADER}")

set(ABSENT "ABSENT-NOTFOUND")
find_file(ABSENT none.h ${here})
message(STATUS "R absent=${ABSENT}")

# The loop projects write: one lookup a name, those found collected.
function(collect result)
  set(found "")
  foreach(name one none two)
    unset(ITEM CACHE)
    set(ITEM "ITEM-NOTFOUND")
    find_file(ITEM ${name}.h ${here})
    if(ITEM)
      list(APPEND found "${ITEM}")
    endif()
  endforeach()
  set(${result} "${found}" PARENT_SCOPE)
endfunction()
collect(found)
message(STATUS "R items=${found}")

# With the cache entry left, equal to the variable.
foreach(name none two)
  set(KEPT "KEPT-NOTFOUND")
  find_file(KEPT ${name}.h ${here})
  message(STATUS "R kept=${KEPT}")
endforeach()

# Whether the variable outlives the find is for the project's policies to say (CMP0126).
set(ONCE "ONCE-NOTFOUND")
foreach(name one two)
  unset(ONCE CACHE)
  find_file(ONCE ${name}.h ${here})
  message(STATUS "R once=${ONCE}")
endforeach()

# No variable of the project's: none is made, and the cache entry goes when it is unset.
find_file(CACHED one.h ${here})
unset(CACHED CACHE)
message(STATUS "R cached=${CACHED}")

set(GIVEN "${CMAKE_CURRENT_SOURCE_DIR}/inc/two.h")
find_file(GIVEN one.h ${here})
message(STATUS "R given=${GIVEN}")

find_file(LOCAL one.h ${here} NO_CACHE)
message(STATUS "R local=${LOCAL}")
