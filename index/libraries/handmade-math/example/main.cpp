#include <HandmadeMath.h>

int main() {
    return HMM_DotV3(HMM_V3(1, 2, 3), HMM_V3(4, 5, 6)) == 32.0f ? 0 : 1;
}
