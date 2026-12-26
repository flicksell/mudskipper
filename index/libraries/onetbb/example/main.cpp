#include <oneapi/tbb/version.h>

int main() {
    return TBB_runtime_interface_version() > 0 ? 0 : 1;
}
