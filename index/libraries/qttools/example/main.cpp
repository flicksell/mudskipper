#include <QApplication>
#include <QLabel>
#include <QSqlDatabase>
#include <QSvgRenderer>
#include <QTranslator>

int main(int argc, char **argv) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QApplication app(argc, argv);
    QTranslator german;
    if (!german.load(":/i18n/app_de.qm") || !QCoreApplication::installTranslator(&german)) {
        return 1;
    }
    QSqlDatabase database = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"));
    database.setDatabaseName(QStringLiteral(":memory:"));
    if (!database.open()) {
        return 3;
    }
    const QSvgRenderer logo(QStringLiteral(":/logo.svg"));
    const QLabel label(QCoreApplication::translate("App", "Hello"));
    return logo.isValid() && label.text() == QStringLiteral("Hallo") ? 0 : 2;
}
