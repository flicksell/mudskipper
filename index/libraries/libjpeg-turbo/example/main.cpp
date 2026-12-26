#include <cstdio>
extern "C" {
#include <jpeglib.h>
}

int main() {
    jpeg_compress_struct cinfo{};
    jpeg_error_mgr jerr{};
    cinfo.err = jpeg_std_error(&jerr);
    jpeg_create_compress(&cinfo);
    jpeg_destroy_compress(&cinfo);
    return 0;
}
