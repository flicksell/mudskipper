#include <sodium.h>

int main() {
    return sodium_version_string() != nullptr ? 0 : 1;
}
