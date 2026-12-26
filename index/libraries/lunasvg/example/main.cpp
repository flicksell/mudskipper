#include <lunasvg.h>

int main() {
    auto image = lunasvg::Document::loadFromData("<svg xmlns='http://www.w3.org/2000/svg' width='10' height='20'/>");
    return image && image->width() == 10 && image->height() == 20 ? 0 : 1;
}
