#include <FastNoiseLite.h>

int main() {
    FastNoiseLite noise(1337);
    float value = noise.GetNoise(12.5f, 3.25f);
    return value >= -1.0f && value <= 1.0f ? 0 : 1;
}
