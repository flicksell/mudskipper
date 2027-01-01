#include <render/image.hpp>

int main() { return render::draw(8, 8, {0, 0, 1}).pixels.size() == 64 ? 0 : 1; }
