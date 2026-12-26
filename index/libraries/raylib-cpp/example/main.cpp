#include <raylib-cpp.hpp>

int main() {
    raylib::Vector2 v(3.0f, 4.0f);
    raylib::Color red(255, 0, 0, 255);
    return v.Length() == 5.0f && red.ToInt() != 0 ? 0 : 1;
}
