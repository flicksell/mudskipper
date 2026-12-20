#include <physfs.h>

int main() {
    PHYSFS_Version ver{};
    PHYSFS_getLinkedVersion(&ver);
    return ver.major == 3 ? 0 : 1;
}
