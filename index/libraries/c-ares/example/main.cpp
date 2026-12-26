#include <ares.h>

int main() {
    return ares_version(nullptr) != nullptr ? 0 : 1;
}
