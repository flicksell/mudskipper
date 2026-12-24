# The program calls OpenGL itself (glClear). OpenGL is part of the system, not a dependency, and
# mud.toml has no key for a system library.
find_package(OpenGL REQUIRED)
target_link_libraries(bin_imgui-app PRIVATE OpenGL::GL)
