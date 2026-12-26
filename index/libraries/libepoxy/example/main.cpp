#include <epoxy/gl.h>

int main() {
    return epoxy_extension_in_string("GL_ARB_foo GL_ARB_bar", "GL_ARB_bar") &&
           !epoxy_extension_in_string("GL_ARB_foo GL_ARB_bar", "GL_ARB_baz") ? 0 : 1;
}
