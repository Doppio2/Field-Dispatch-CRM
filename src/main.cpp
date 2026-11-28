#include "storage.h"
#include "window.h"

#include <QApplication>
#include <QDir>
#include <QMessageBox>
#include <QSqlDatabase>
#include <QSqlError>
#include <QStandardPaths>
#include <QtPlugin>

#if defined(Q_OS_WIN)
Q_IMPORT_PLUGIN(QWindowsIntegrationPlugin)
#else
Q_IMPORT_PLUGIN(QXcbIntegrationPlugin)
#endif
Q_IMPORT_PLUGIN(QSQLiteDriverPlugin)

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
