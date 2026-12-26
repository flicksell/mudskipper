#include <capstone/capstone.h>

int main() {
    int major = 0, minor = 0;
    unsigned int ver = cs_version(&major, &minor);
    return ver > 0 ? 0 : 1;
}
