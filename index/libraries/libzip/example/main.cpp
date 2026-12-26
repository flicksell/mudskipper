#include <zip.h>

int main() {
    return zip_libzip_version() != nullptr ? 0 : 1;
}
