#include <xsimd/xsimd.hpp>

int main() {
    xsimd::batch<float> b(1.0f);
    return xsimd::reduce_add(b) > 0.0f ? 0 : 1;
}
