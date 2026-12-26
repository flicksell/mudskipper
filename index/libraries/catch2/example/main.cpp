#include <catch2/catch_version.hpp>

int main() {
    return Catch::libraryVersion().majorVersion == 3 ? 0 : 1;
}
