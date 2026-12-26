#include <QBluetoothAddress>

int main() {
    QBluetoothAddress address("11:22:33:44:55:66");
    return !address.isNull() ? 0 : 1;
}
