#include <gflags/gflags.h>

int main() {
    return gflags::VersionString() != nullptr ? 0 : 1;
}
