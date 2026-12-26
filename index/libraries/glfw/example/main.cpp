#include <GLFW/glfw3.h>

int main() {
    return glfwGetVersionString() != nullptr ? 0 : 1;
}
