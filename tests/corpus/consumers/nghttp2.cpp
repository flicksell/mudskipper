// nghttp2.h uses ssize_t, which MSVC does not define: its users define it.
#ifdef _MSC_VER
#include <BaseTsd.h>
typedef SSIZE_T ssize_t;
#endif
#include <nghttp2/nghttp2.h>

int main() {
    const nghttp2_info *info = nghttp2_version(0);
    return (info && info->version_num > 0) ? 0 : 1;
}
