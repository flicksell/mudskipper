#include <QSvgRenderer>

int main() {
    QSvgRenderer r;
    return !r.isValid() ? 0 : 1;
}
