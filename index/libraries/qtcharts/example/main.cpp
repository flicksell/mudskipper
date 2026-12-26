#include <QLineSeries>

int main() {
    QLineSeries series;
    series.append(1, 2);
    return series.count() == 1 ? 0 : 1;
}
