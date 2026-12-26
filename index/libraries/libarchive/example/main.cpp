#define LIBARCHIVE_STATIC
#include <archive.h>

int main() {
    struct archive *a = archive_read_new();
    if (a == nullptr) return 1;
    int ok = archive_read_support_filter_gzip(a) == ARCHIVE_OK &&
             archive_read_support_filter_zstd(a) == ARCHIVE_OK &&
             archive_read_support_filter_xz(a) == ARCHIVE_OK &&
             archive_read_support_format_all(a) == ARCHIVE_OK;
    archive_read_free(a);
    return ok ? 0 : 1;
}
