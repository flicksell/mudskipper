#include <glad/glad.h>

static void* null_loader(const char*) {
    return nullptr;
}

int main() {
    return gladLoadGLLoader(null_loader) == 0 ? 0 : 1;
}
