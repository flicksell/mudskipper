#include <vector>
#include <lodepng.h>

int main() {
    std::vector<unsigned char> pixel{1, 2, 3, 255}, png, back;
    unsigned width = 0, height = 0;
    if (lodepng::encode(png, pixel, 1, 1) != 0) return 1;
    if (lodepng::decode(back, width, height, png) != 0) return 2;
    return back == pixel ? 0 : 3;
}
