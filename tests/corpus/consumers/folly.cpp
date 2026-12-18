#include <folly/FBString.h>

int main() {
    folly::fbstring s("mudskipper");
    return s.size() == 10 ? 0 : 1;
}
