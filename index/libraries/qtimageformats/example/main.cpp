#include <QtPlugin>
#include <QJsonObject>

int main() {
    extern const QStaticPlugin qt_static_plugin_QTgaPlugin();
    return qt_static_plugin_QTgaPlugin().metaData().isEmpty() ? 1 : 0;
}
