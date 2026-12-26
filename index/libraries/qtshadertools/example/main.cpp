#include <QCoreApplication>

int main() {
    return qVersion() != nullptr ? 0 : 1;
}
