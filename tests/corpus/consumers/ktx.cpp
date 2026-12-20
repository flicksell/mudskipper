#include <ktx.h>

int main() {
    return ktxErrorString(KTX_SUCCESS) != nullptr ? 0 : 1;
}
