#define STB_IMAGE_IMPLEMENTATION
#include <stb_image.h>

int main() {
    stbi_set_flip_vertically_on_load(0);
    return 0;
}
