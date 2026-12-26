#include <nanovg.h>

int main() {
    return nvgRGB(255, 0, 0).r == 1.0f ? 0 : 1;
}
