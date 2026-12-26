#include <Eigen/Dense>

int main() {
    Eigen::Vector2d v(1.0, 2.0);
    return (v.x() + v.y() == 3.0) ? 0 : 1;
}
