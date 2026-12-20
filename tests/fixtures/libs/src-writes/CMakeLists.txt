cmake_minimum_required(VERSION 3.20)
project(srcwrites C)
# A library that writes into its own source folder, as some do: while it configures
# (SRCWRITES_WHEN=configure), builds (build) or installs (install).
set(SRCWRITES_WHEN "configure" CACHE STRING "configure, build or install")
# A copy of part of the source in the build folder, made before the write: file(COPY) keeps the
# permissions, so a read-only source leaves read-only folders here when the write is refused.
file(COPY "${CMAKE_CURRENT_SOURCE_DIR}/data" DESTINATION "${CMAKE_CURRENT_BINARY_DIR}")
set(written "${CMAKE_CURRENT_SOURCE_DIR}/data/written.txt")
if(SRCWRITES_WHEN STREQUAL "configure")
  file(WRITE "${written}" "configure\n")
elseif(SRCWRITES_WHEN STREQUAL "build")
  add_custom_target(srcwrites_write ALL
    COMMAND "${CMAKE_COMMAND}" "-DFILE=${written}" -P "${CMAKE_CURRENT_SOURCE_DIR}/write.cmake")
elseif(SRCWRITES_WHEN STREQUAL "install")
  install(CODE "file(WRITE \"${written}\" \"install\\n\")")
else()
  message(FATAL_ERROR "SRCWRITES_WHEN is configure, build or install, not ${SRCWRITES_WHEN}")
endif()
add_library(srcwrites STATIC srcwrites.c)
target_include_directories(srcwrites PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
                                            $<INSTALL_INTERFACE:include>)
install(TARGETS srcwrites EXPORT srcwritesTargets ARCHIVE DESTINATION lib)
install(DIRECTORY include/ DESTINATION include)
install(EXPORT srcwritesTargets NAMESPACE srcwrites:: DESTINATION lib/cmake/srcwrites)
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/srcwritesConfig.cmake"
     "include(\"\${CMAKE_CURRENT_LIST_DIR}/srcwritesTargets.cmake\")\n")
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/srcwritesConfig.cmake" DESTINATION lib/cmake/srcwrites)
