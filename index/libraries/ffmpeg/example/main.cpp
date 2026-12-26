#define __STDC_CONSTANT_MACROS
#include <cstdint>

extern "C" {
#include <libavutil/avutil.h>
#include <libavcodec/avcodec.h>
}

int main() {
    return avutil_version() > 0 && avcodec_version() > 0 ? 0 : 1;
}
