#include "storage.h"
#include "window.h"

#include <QApplication>
#include <QDir>
#include <QMessageBox>
#include <QSqlDatabase>
#include <QSqlError>
#include <QStandardPaths>

#if defined(FIELD_DISPATCH_STATIC_WINDOWS)
#include <QtPlugin>

Q_IMPORT_PLUGIN(QWindowsIntegrationPlugin)
Q_IMPORT_PLUGIN(QSQLiteDriverPlugin)
#endif

int
main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("FieldDispatch"));
    QApplication::setApplicationDisplayName(QStringLiteral("Сервис CRM"));

    const QString data_directory = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    if(data_directory.isEmpty() || !QDir().mkpath(data_directory))
    {
        QMessageBox::critical(nullptr, QStringLiteral("Ошибка запуска"),
                              QStringLiteral("Не удалось создать папку для базы заявок."));
        return 1;
    }

    QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"));
    db.setDatabaseName(QDir(data_directory).filePath(QStringLiteral("dispatch.sqlite3")));
    if(!db.open())
    {
        QMessageBox::critical(nullptr, QStringLiteral("Ошибка запуска"), db.lastError().text());
        return 1;
    }

    QString error;
    if(!dispatch::initialize_database(db, error))
    {
        QMessageBox::critical(nullptr, QStringLiteral("Ошибка запуска"), error);
        return 1;
    }

    return dispatch::run_window(db);
}
