# Compiles shaders/*.vert and *.frag to SPIR-V during the build. Each becomes a header with an array
# of words, named after the file: mesh.vert is mesh_vert in shaders/mesh.vert.h.
# glslang::glslang-standalone is the compiler that comes with the library glslang.
set(compiled "${CMAKE_BINARY_DIR}/shaders")
file(MAKE_DIRECTORY "${compiled}")
file(GLOB shaders CONFIGURE_DEPENDS "${MUD_PROJECT_DIR}/shaders/*.vert" "${MUD_PROJECT_DIR}/shaders/*.frag")
foreach(shader IN LISTS shaders)
  cmake_path(GET shader FILENAME name)
  string(REPLACE "." "_" variable "${name}")
  set(header "${compiled}/${name}.h")
  add_custom_command(
    OUTPUT "${header}"
    COMMAND glslang::glslang-standalone --quiet --target-env vulkan1.3 --vn "${variable}"
            --depfile "${header}.d" -o "${header}" "${shader}"
    DEPENDS "${shader}"
    DEPFILE "${header}.d"  # the files a shader includes
    COMMENT "Compiling ${name}"
    VERBATIM
  )
  target_sources(${MUD_LIB} PRIVATE "${header}")
endforeach()
target_include_directories(${MUD_LIB} PRIVATE "${CMAKE_BINARY_DIR}")

if(WIN32)
  target_link_libraries(${MUD_LIB} PUBLIC d3d12 dxgi)
elseif(APPLE)
  # Where the program looks for libvulkan.dylib or libMoltenVK.dylib: Homebrew's folder. The
  # installer of the Vulkan SDK puts them into /usr/local/lib, where volk looks by itself.
  foreach(target IN LISTS MUD_BINS MUD_TESTS)
    set_property(TARGET ${target} APPEND PROPERTY BUILD_RPATH /opt/homebrew/lib)
  endforeach()
endif()
