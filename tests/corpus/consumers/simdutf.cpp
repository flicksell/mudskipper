#include <simdutf.h>

int main() {
    return simdutf::validate_utf8("hello", 5) ? 0 : 1;
}
