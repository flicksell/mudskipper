#include <nghttp2/nghttp2.h>

int main() {
    const nghttp2_info *info = nghttp2_version(0);
    return (info && info->version_num > 0) ? 0 : 1;
}
