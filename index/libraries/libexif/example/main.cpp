#include <libexif/exif-data.h>

int main() {
    ExifData *ed = exif_data_new();
    if (!ed) return 1;
    exif_data_unref(ed);
    return 0;
}
