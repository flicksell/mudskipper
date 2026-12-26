# A static library that needs tern and installs a CMake package and a .pc file that name it as the
# linker's flag alone, as many hand-written ones do.
cmake_minimum_required(VERSION 3.20)
project(finch VERSION 1.0.0 LANGUAGES C)
find_package(tern REQUIRED)
add_library(finch STATIC finch.c)
target_link_libraries(finch PRIVATE tern::tern)
install(TARGETS finch DESTINATION lib)
install(FILES finch.h DESTINATION include)
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/finch-config.cmake" [=[
get_filename_component(finch_prefix "${CMAKE_CURRENT_LIST_DIR}/../../.." ABSOLUTE)
file(GLOB finch_file "${finch_prefix}/lib/*finch.*")
if(NOT TARGET finch::finch)
  add_library(finch::finch STATIC IMPORTED)
  set_target_properties(finch::finch PROPERTIES IMPORTED_LOCATION "${finch_file}"
    INTERFACE_INCLUDE_DIRECTORIES "${finch_prefix}/include"
    INTERFACE_LINK_LIBRARIES "$<LINK_ONLY:-ltern>")
  add_library(finch::named STATIC IMPORTED)
  set_target_properties(finch::named PROPERTIES IMPORTED_LOCATION "${finch_file}"
    INTERFACE_INCLUDE_DIRECTORIES "${finch_prefix}/include"
    INTERFACE_LINK_LIBRARIES tern)
endif()
set(FINCH_LIBRARIES "${finch_file}" tern)
set(FINCH_INCLUDE_DIRS "${finch_prefix}/include")
]=])
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/finch-config.cmake" DESTINATION lib/cmake/finch)
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/finch.pc" "prefix=${CMAKE_INSTALL_PREFIX}
libdir=\${prefix}/lib

Name: finch
Description: finch
Version: 1.0.0
Cflags: -I\${prefix}/include
Libs: -L\${libdir} -lfinch -ltern
")
# As a library that can be shared too writes them: what only a static one's users link is private,
# in the file itself and in a module it requires.
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/finch-private.pc" "prefix=${CMAKE_INSTALL_PREFIX}

Name: finch-private
Description: finch
Version: 1.0.0
Requires.private: finch-needs
Cflags: -I\${prefix}/include
Libs: -L\${prefix}/lib -lfinch
")
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/finch-needs.pc" "Name: finch-needs
Description: what finch needs
Version: 1.0.0
Libs.private: -ltern
")
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/finch.pc" "${CMAKE_CURRENT_BINARY_DIR}/finch-private.pc"
  "${CMAKE_CURRENT_BINARY_DIR}/finch-needs.pc" DESTINATION lib/pkgconfig)
