#include <Imath/ImathVec.h>
#include <Imath/half.h>

int main() {
    Imath::V3f v(1.0f, 2.0f, 3.0f);
    half h(1.5f);
    return (v.x == 1.0f && static_cast<float>(h) == 1.5f) ? 0 : 1;
}
