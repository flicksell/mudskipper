#include <hb.h>

int main() {
    return hb_version_string() != nullptr ? 0 : 1;
}
