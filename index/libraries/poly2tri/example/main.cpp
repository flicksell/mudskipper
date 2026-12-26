#include <vector>
#include <poly2tri/poly2tri.h>

int main() {
    p2t::Point a(0, 0), b(1, 0), c(1, 1), d(0, 1);
    p2t::CDT cdt(std::vector<p2t::Point*>{&a, &b, &c, &d});
    cdt.Triangulate();
    return cdt.GetTriangles().size() == 2 ? 0 : 1;
}
