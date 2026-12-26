#include <cglm/call.h>

int main() {
    vec3 a = {1.0f, 2.0f, 3.0f};
    vec3 b = {4.0f, 5.0f, 6.0f};
    return glmc_vec3_dot(a, b) == 32.0f ? 0 : 1;
}
