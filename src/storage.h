#pragma once

#include <QDate>
#include <QDateTime>
#include <QString>

#include <cstdint>
#include <vector>

class QIODevice;
class QSqlDatabase;

namespace dispatch
{
    inline constexpr double max_job_coordinate_km = 1000.0;

    enum class Job_Status
    {
        pending,
        in_progress,
        done
    };

    struct Job
    {
        std::int64_t id = 0;
        QString client;
        QString address;
        QDate date;
        Job_Status status = Job_Status::pending;
        double x = 0.0;
        double y = 0.0;
        std::int64_t client_id = 0;
    };

    struct Client
    {
        std::int64_t id = 0;
        QString name;
        QString phone;
        QString email;
    };

    struct Client_Note
    {
        std::int64_t id = 0;
        std::int64_t client_id = 0;
        QString text;
        QDateTime created_at;
    };

    bool initialize_database(QSqlDatabase &db, QString &error);
    std::vector<Job> load_jobs(QSqlDatabase &db, QString &error);
    bool save_job(QSqlDatabase &db, Job &job, QString &error);
    bool import_jobs(QSqlDatabase &db, QIODevice &input, qsizetype &imported_count, QString &error);
    std::vector<Client> load_clients(QSqlDatabase &db, QString &error);
    bool save_client(QSqlDatabase &db, Client &client, QString &error);
    std::vector<Client_Note> load_client_notes(QSqlDatabase &db, std::int64_t client_id, QString &error);
    bool save_client_note(QSqlDatabase &db, Client_Note &note, QString &error);
}
