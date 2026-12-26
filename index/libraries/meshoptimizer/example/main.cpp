#include <meshoptimizer.h>

int main() {
    float vertices[9] = {0, 0, 0, 1, 0, 0, 0, 1, 0};
    unsigned int remap[3] = {};
    size_t unique = meshopt_generateVertexRemap(remap, nullptr, 3, vertices, 3, 3 * sizeof(float));
    return unique == 3 ? 0 : 1;
}
