#include <ft2build.h>
#include FT_FREETYPE_H

int main() {
    FT_Library lib = nullptr;
    if (FT_Init_FreeType(&lib) != 0) return 1;
    FT_Done_FreeType(lib);
    return 0;
}
