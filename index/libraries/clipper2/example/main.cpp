#include <clipper2/clipper.h>

int main() {
    Clipper2Lib::Paths64 a{Clipper2Lib::MakePath({0, 0, 10, 0, 10, 10, 0, 10})};
    Clipper2Lib::Paths64 b{Clipper2Lib::MakePath({5, 0, 15, 0, 15, 10, 5, 10})};
    auto both = Clipper2Lib::Union(a, b, Clipper2Lib::FillRule::NonZero);
    return Clipper2Lib::Area(both) == 150.0 ? 0 : 1;
}
