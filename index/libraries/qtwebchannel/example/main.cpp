#include <QCoreApplication>
#include <QWebChannel>

int main() {
    int argc = 1;
    char name[] = "consumer";
    char *argv[] = {name, nullptr};
    QCoreApplication app(argc, argv);
    QWebChannel channel;
    return channel.registeredObjects().isEmpty() ? 0 : 1;
}
