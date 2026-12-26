#include <manifold/manifold.h>

int main() {
    return manifold::Manifold::Cube().NumTri() == 12 ? 0 : 1;
}
