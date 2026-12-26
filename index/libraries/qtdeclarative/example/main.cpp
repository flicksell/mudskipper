#include <QCoreApplication>
#include <QJSEngine>

int main() {
    int argc = 1;
    char name[] = "app";
    char* argv[] = {name, nullptr};
    QCoreApplication app(argc, argv);
    QJSEngine engine;
    return engine.evaluate("1 + 2").toInt() == 3 ? 0 : 1;
}
