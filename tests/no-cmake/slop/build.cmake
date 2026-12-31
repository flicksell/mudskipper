find_package(X11 REQUIRED)
find_package(OpenGL REQUIRED)
target_link_libraries(slop PUBLIC X11::X11 X11::Xext X11::Xrender OpenGL::GL OpenGL::GLX)
