#include <glm/glm.hpp>

int main() {
    glm::vec3 v(3.0f, 4.0f, 0.0f);
    return glm::length(v) == 5.0f ? 0 : 1;
}
