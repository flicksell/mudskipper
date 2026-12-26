#include <QSerialPort>

int main() {
    QSerialPort port;
    return !port.isOpen() ? 0 : 1;
}
