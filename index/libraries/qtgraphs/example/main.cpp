#include <QCoreApplication>
#include <QLineSeries>

int main() {
    int argc = 1;
    char name[] = "consumer";
    char *argv[] = {name, nullptr};
    QCoreApplication app(argc, argv);
    QLineSeries series;
    series.append(1, 2);
    return series.count() == 1 ? 0 : 1;
}
