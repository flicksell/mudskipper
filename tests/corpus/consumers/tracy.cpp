#include <common/TracySystem.hpp>

int main() {
    return tracy::GetThreadHandle() != 0 ? 0 : 1;
}
