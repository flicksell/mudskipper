file(GLOB shaders CONFIGURE_DEPENDS "${MUD_PROJECT_DIR}/shaders/*.vert" "${MUD_PROJECT_DIR}/shaders/*.frag")
file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/shaders")
foreach(shader IN LISTS shaders)
  cmake_path(GET shader FILENAME name)
  string(REPLACE "." "_" array "${name}")
  set(out "${CMAKE_CURRENT_BINARY_DIR}/shaders/${name}.h")
  add_custom_command(OUTPUT "${out}"
    COMMAND glslang::glslang-standalone --quiet --target-env vulkan1.1 --vn ${array} --depfile "${out}.d" -o "${out}" "${shader}"
    DEPENDS "${shader}" DEPFILE "${out}.d" VERBATIM)
  target_sources(render PRIVATE "${out}")
endforeach()
target_include_directories(render PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
