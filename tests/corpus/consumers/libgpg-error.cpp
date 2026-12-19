#include <gpg-error.h>

int main() {
    return gpg_error_check_version(nullptr) != nullptr ? 0 : 1;
}
