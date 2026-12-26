#include <re2/re2.h>

int main() {
    return RE2::FullMatch("hello", "h.*o") ? 0 : 1;
}
