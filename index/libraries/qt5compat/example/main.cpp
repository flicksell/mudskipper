#include <QTextCodec>

int main() {
    QTextCodec *codec = QTextCodec::codecForName("UTF-8");
    return codec != nullptr ? 0 : 1;
}
