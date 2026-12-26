#include <hwloc.h>

int main() {
    return hwloc_get_api_version() > 0 ? 0 : 1;
}
