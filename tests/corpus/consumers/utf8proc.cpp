#include <utf8proc.h>

int main() {
    return utf8proc_version() != nullptr ? 0 : 1;
}
