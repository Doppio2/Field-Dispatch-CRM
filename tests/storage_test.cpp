#include "storage.h"

#include <QBuffer>
#include <QByteArray>
#include <QCoreApplication>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QScopeGuard>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QUuid>

#include <cstdlib>

#if defined(FIELD_DISPATCH_STATIC_WINDOWS)
#include <QtPlugin>

Q_IMPORT_PLUGIN(QSQLiteDriverPlugin)
#endif

namespace
{

bool
expect(bool condition, const char *message, const QString &detail = {})
{
    if(!condition)
    {
        qCritical().noquote() << message << detail;
    }

    return condition;
}

bool
execute_sql(QSqlDatabase &db, const QString &sql, const char *message)
{
    QSqlQuery query(db);
    const bool executed = query.exec(sql);

    return expect(executed, message, query.lastError().text());
}

std::int64_t
legacy_client_id(QSqlDatabase &db)
{
    QString error;
    const auto jobs = dispatch::load_jobs(db, error);
    if(!expect(error.isEmpty(), "Could not read legacy jobs after migration.", error) ||
       !expect(jobs.size() == 2 && jobs[0].id == 12 && jobs[1].id == 44,
               "Migration must preserve both job IDs."))
    {
        return 0;
    }

    const auto clients = dispatch::load_clients(db, error);
    if(!expect(error.isEmpty(), "Could not read the migrated client.", error) ||
       !expect(clients.size() == 1 && clients[0].name == QStringLiteral("Legacy client"),
               "Both legacy spellings must form one client."))
    {
        return 0;
    }

    const auto id = clients[0].id;
    if(!expect(id > 0 && jobs[0].client_id == id && jobs[1].client_id == id,
               "Both legacy jobs must link to the migrated client.") ||
       !expect(jobs[0].address == QStringLiteral("First visit") && jobs[0].status == dispatch::Job_Status::pending &&
                   jobs[1].address == QStringLiteral("Second visit") && jobs[1].status == dispatch::Job_Status::done,
               "Migration must preserve the existing job data."))
    {
        return 0;
    }

    return id;
}

std::int64_t
migrate_legacy_database(QSqlDatabase &db)
{
    if(!execute_sql(db, QStringLiteral(R"sql(
        CREATE TABLE jobs (
            id INTEGER PRIMARY KEY,
            client TEXT NOT NULL,
            address TEXT NOT NULL,
            visit_date TEXT NOT NULL,
            status TEXT NOT NULL CHECK (status IN ('pending', 'in_progress', 'done')),
            x REAL NOT NULL,
            y REAL NOT NULL
        )
    )sql"), "Could not create the legacy schema.") ||
       !execute_sql(db, QStringLiteral(R"sql(
        INSERT INTO jobs (id, client, address, visit_date, status, x, y) VALUES
            (12, 'Legacy client', 'First visit', '2026-11-27', 'pending', 1.0, 2.0),
            (44, ' Legacy client ', 'Second visit', '2026-11-28', 'done', 2.0, 1.0)
    )sql"), "Could not seed the legacy schema."))
    {
        return 0;
    }

    QString error;
    const bool initialized = dispatch::initialize_database(db, error);
    if(!expect(initialized, "Could not migrate the legacy database.", error))
    {
        return 0;
    }

    const auto client_id = legacy_client_id(db);
    if(client_id == 0)
    {
        return 0;
    }

    const bool initialized_again = dispatch::initialize_database(db, error);
    if(!expect(initialized_again, "Could not initialize the migrated database again.", error) ||
       !expect(legacy_client_id(db) == client_id, "Second initialization changed the migrated client ID."))
    {
        return 0;
    }

    return client_id;
}

bool
preserves_note_after_reopen(QSqlDatabase &db, std::int64_t client_id)
{
    QString error;
    dispatch::Client_Note note{0, client_id, QStringLiteral("Call back\nbefore noon"), {}};
    const bool saved = dispatch::save_client_note(db, note, error);
    if(!expect(saved && note.id > 0 && note.created_at.isValid(), "Could not save the note.", error))
    {
        return false;
    }

    db.close();
    const bool reopened = db.open();
    if(!expect(reopened, "Could not reopen the database file.", db.lastError().text()))
    {
        return false;
    }

    const auto notes = dispatch::load_client_notes(db, client_id, error);

    return expect(error.isEmpty(), "Could not read the persisted note.", error) &&
           expect(notes.size() == 1 && notes[0].id == note.id && notes[0].client_id == client_id &&
                      notes[0].text == note.text && notes[0].created_at == note.created_at,
                  "The note must retain its ID, client, text and timestamp after reopen.");
}

bool
rolls_back_failed_import(QSqlDatabase &db, std::int64_t client_id)
{
    if(!execute_sql(db, QStringLiteral(R"sql(
        CREATE TRIGGER reject_imported_job BEFORE INSERT ON jobs
        WHEN NEW.address = 'Blocked address'
        BEGIN
            SELECT RAISE(ABORT, 'storage test rejected job');
        END
    )sql"), "Could not install the test trigger."))
    {
        return false;
    }

    QBuffer csv;
    csv.setData(QByteArrayLiteral("client,address,date,status,x,y\n"
                                  "First new client,Good address,2026-11-29,pending,1,2\n"
                                  "Second new client,Blocked address,2026-11-29,pending,3,4\n"));
    if(!expect(csv.open(QIODevice::ReadOnly), "Could not open the test CSV."))
    {
        return false;
    }

    QString error;
    qsizetype imported = 99;
    const bool succeeded = dispatch::import_jobs(db, csv, imported, error);

    return expect(!succeeded && imported == 0 && error.contains(QStringLiteral("storage test rejected job")),
                  "The second job must abort the import and produce zero imported jobs.", error) &&
           expect(legacy_client_id(db) == client_id,
                  "Rollback must preserve existing jobs and clients without adding partial records.");
}

}

int
main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    const auto suffix = QUuid::createUuid().toString(QUuid::WithoutBraces);
    const auto filename = QDir::current().filePath(QStringLiteral("storage-test-%1.sqlite3").arg(suffix));
    const auto remove_file = qScopeGuard([&filename] { QFile::remove(filename); });
    const auto connection_name = QStringLiteral("storage-test");
    const auto remove_connection = qScopeGuard([&connection_name] { QSqlDatabase::removeDatabase(connection_name); });
    auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connection_name);
    db.setDatabaseName(filename);
    const bool opened = db.open();
    if(!expect(opened, "Could not open the isolated database file.", db.lastError().text()))
    {
        return EXIT_FAILURE;
    }

    const auto client_id = migrate_legacy_database(db);
    const bool passed = client_id != 0 && rolls_back_failed_import(db, client_id) && preserves_note_after_reopen(db, client_id);

    return passed ? EXIT_SUCCESS : EXIT_FAILURE;
}
