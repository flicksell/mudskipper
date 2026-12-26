#include <nanosvg.h>
#include <nanosvgrast.h>

int main() {
    char text[] = "<svg width='10' height='20'></svg>";
    NSVGimage* image = nsvgParse(text, "px", 96);
    NSVGrasterizer* raster = nsvgCreateRasterizer();
    bool ok = image && raster && image->width == 10;
    nsvgDeleteRasterizer(raster);
    nsvgDelete(image);
    return ok ? 0 : 1;
}
