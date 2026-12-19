#include <GL/glew.h>

int main() {
    return glewGetString(GLEW_VERSION) != nullptr ? 0 : 1;
}
