#include "storage.h"

#include <QByteArray>
#include <QIODevice>
#include <QScopeGuard>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QStringDecoder>
#include <QStringList>
#include <QStringView>
#include <QVariant>

#include <cmath>
#include <optional>
#include <utility>

namespace dispatch
{
    namespace
    {
        const auto insert_job_sql = QStringLiteral(
            "INSERT INTO jobs (client, address, visit_date, status, x, y, client_id) "
            "VALUES (:client, :address, :visit_date, :status, :x, :y, :client_id)");

        enum class Field_State
        {
            empty,
            unquoted,
            quoted,
            closed
        };

        QString
        status_name(Job_Status status)
        {
            switch(status)
            {
                case Job_Status::pending:
                {
                    return QStringLiteral("pending");
                }
                case Job_Status::in_progress:
                {
                    return QStringLiteral("in_progress");
                }
                case Job_Status::done:
                {
                    return QStringLiteral("done");
                }
            }

            return {};
        }

        std::optional<Job_Status>
        parse_status(QStringView name)
        {
            if(name == u"pending")
            {
                return Job_Status::pending;
            }
            if(name == u"in_progress")
            {
                return Job_Status::in_progress;
            }
            if(name == u"done")
            {
                return Job_Status::done;
            }

            return std::nullopt;
        }

        QString
        validation_error(const Job &job)
        {
            if((job.client_id == 0 && job.client.trimmed().isEmpty()) || job.address.trimmed().isEmpty())
            {
                return QStringLiteral("Укажите клиента и адрес.");
            }
            if(job.date.toString(Qt::ISODate).isEmpty())
            {
                return QStringLiteral("Укажите дату в формате ГГГГ-ММ-ДД.");
            }
            if(status_name(job.status).isEmpty())
            {
                return QStringLiteral("Укажите статус pending, in_progress или done.");
            }
            if(!std::isfinite(job.x) || !std::isfinite(job.y) ||
               std::abs(job.x) > max_job_coordinate_km || std::abs(job.y) > max_job_coordinate_km)
            {
                return QStringLiteral("Координаты должны быть в диапазоне от −%1 до %1 км.")
                    .arg(max_job_coordinate_km);
            }

            return {};
        }

        void
        bind_job(QSqlQuery &query, const Job &job)
        {
            query.bindValue(QStringLiteral(":client"), job.client);
            query.bindValue(QStringLiteral(":client_id"), static_cast<qlonglong>(job.client_id));
            query.bindValue(QStringLiteral(":address"), job.address);
            query.bindValue(QStringLiteral(":visit_date"), job.date.toString(Qt::ISODate));
            query.bindValue(QStringLiteral(":status"), status_name(job.status));
            query.bindValue(QStringLiteral(":x"), job.x);
            query.bindValue(QStringLiteral(":y"), job.y);
        }

        bool
        resolve_job_client(QSqlDatabase &db, Job &job, QString &error)
        {
            QSqlQuery query(db);
            const bool by_name = job.client_id == 0;
            if(by_name)
            {
                job.client = job.client.trimmed();
                if(!query.prepare(QStringLiteral("INSERT INTO clients (name) VALUES (:name) ON CONFLICT(name) DO NOTHING")))
                {
                    error = QStringLiteral("Не удалось подготовить связи клиентов: %1").arg(query.lastError().text());
                    return false;
                }
                query.bindValue(QStringLiteral(":name"), job.client);
                if(!query.exec())
                {
                    error = QStringLiteral("Не удалось связать заявку с клиентом: %1").arg(query.lastError().text());
                    return false;
                }
            }

            if(!query.prepare(by_name ? QStringLiteral("SELECT id, name FROM clients WHERE name = :value")
                                     : QStringLiteral("SELECT id, name FROM clients WHERE id = :value")))
            {
                error = QStringLiteral("Не удалось подготовить поиск клиента: %1").arg(query.lastError().text());
                return false;
            }
            query.bindValue(QStringLiteral(":value"), by_name ? QVariant(job.client) : QVariant(static_cast<qlonglong>(job.client_id)));

            if(!query.exec() || !query.next())
            {
                error = query.lastError().isValid()
                    ? QStringLiteral("Не удалось прочитать клиента: %1").arg(query.lastError().text())
                    : QStringLiteral("Клиент заявки отсутствует в базе.");
                return false;
            }

            job.client_id = query.value(0).toLongLong();
            job.client = query.value(1).toString();

            return true;
        }

        bool
        read_row(QStringView csv, qsizetype &offset, qsizetype &line, QStringList &fields)
        {
            fields.clear();
            QString field;
            auto state = Field_State::empty;

            while(offset < csv.size())
            {
                const QChar character = csv.at(offset++);
                if(state == Field_State::quoted)
                {
                    if(character == u'"')
                    {
                        state = Field_State::closed;
                    }
                    else
                    {
                        field += character;
                        if(character == u'\n' ||
                           (character == u'\r' && (offset == csv.size() || csv.at(offset) != u'\n')))
                        {
                            ++line;
                        }
                    }

                    continue;
                }
                if(state == Field_State::closed && character == u'"')
                {
                    // In a quoted field, two consecutive quotes encode one quote.
                    field += character;
                    state = Field_State::quoted;
                    continue;
                }
                if(character == u',')
                {
                    fields.append(std::move(field));
                    field.clear();
                    state = Field_State::empty;
                    continue;
                }
                if(character == u'\r' || character == u'\n')
                {
                    if(character == u'\r' && offset < csv.size() && csv.at(offset) == u'\n')
                    {
                        ++offset;
                    }

                    ++line;
                    fields.append(std::move(field));
                    return true;
                }
                if(character == u'"' && state == Field_State::empty)
                {
                    state = Field_State::quoted;
                    continue;
                }
                if(state == Field_State::closed || character == u'"')
                {
                    return false;
                }

                field += character;
                state = Field_State::unquoted;
            }

            fields.append(std::move(field));
            return state != Field_State::quoted;
        }

        bool
        read_csv(QIODevice &input, std::vector<Job> &jobs, QString &error)
        {
            QByteArray bytes;
            char buffer[8192];
            for(qint64 size = input.read(buffer, sizeof(buffer));
                size != 0;
                size = input.read(buffer, sizeof(buffer)))
            {
                if(size < 0)
                {
                    error = QStringLiteral("Не удалось прочитать CSV: %1").arg(input.errorString());
                    return false;
                }
                bytes.append(buffer, size);
            }

            QStringDecoder decoder(QStringConverter::Utf8, QStringConverter::Flag::Stateless);
            const QString csv = decoder(bytes);
            if(decoder.hasError())
            {
                error = QStringLiteral("Сохраните CSV в кодировке UTF-8.");
                return false;
            }

            qsizetype offset = 0;
            qsizetype line = 1;
            QStringList fields;
            const QStringList header{
                QStringLiteral("client"), QStringLiteral("address"), QStringLiteral("date"),
                QStringLiteral("status"), QStringLiteral("x"), QStringLiteral("y")
            };
            if(!read_row(csv, offset, line, fields) || fields != header)
            {
                error = QStringLiteral("Ожидается заголовок CSV: client,address,date,status,x,y.");
                return false;
            }

            while(offset < csv.size())
            {
                const qsizetype row_line = line;
                if(!read_row(csv, offset, line, fields))
                {
                    error = QStringLiteral("Строка %1: ошибка в кавычках CSV.").arg(row_line);
                    return false;
                }
                if(fields.size() == 1 && fields.front().trimmed().isEmpty())
                {
                    continue;
                }
                if(fields.size() != header.size())
                {
                    error = QStringLiteral("Строка %1: ожидается шесть столбцов.").arg(row_line);
                    return false;
                }

                const QString date_text = fields.at(2).trimmed();
                const auto date = QDate::fromString(date_text, Qt::ISODate);
                const auto status = parse_status(fields.at(3).trimmed());
                bool x_valid = false;
                bool y_valid = false;
                const double x = fields.at(4).toDouble(&x_valid);
                const double y = fields.at(5).toDouble(&y_valid);
                if(!date.isValid() || date.toString(Qt::ISODate) != date_text || !status || !x_valid || !y_valid)
                {
                    error = QStringLiteral("Строка %1: проверьте дату (ГГГГ-ММ-ДД), статус и координаты.")
                        .arg(row_line);
                    return false;
                }

                Job job{0, fields.at(0), fields.at(1), date, *status, x, y};
                const QString reason = validation_error(job);
                if(!reason.isEmpty())
                {
                    error = QStringLiteral("Строка %1: %2").arg(row_line).arg(reason);
                    return false;
                }

                jobs.push_back(std::move(job));
            }

            if(jobs.empty())
            {
                error = QStringLiteral("В CSV нет заявок.");
                return false;
            }

            return true;
        }
    }

    bool
    initialize_database(QSqlDatabase &db, QString &error)
    {
        error.clear();
        QSqlQuery query(db);
        if(!query.exec(QStringLiteral("PRAGMA foreign_keys = ON")))
        {
            error = QStringLiteral("Не удалось включить проверку связей в базе: %1").arg(query.lastError().text());
            return false;
        }
        if(!db.transaction())
        {
            error = QStringLiteral("Не удалось открыть транзакцию для обновления базы: %1").arg(db.lastError().text());
            return false;
        }
        auto rollback = qScopeGuard([&db] { db.rollback(); });

        for(const QString &statement : {
                QStringLiteral(R"sql(
                    CREATE TABLE IF NOT EXISTS clients (
                        id INTEGER PRIMARY KEY,
                        name TEXT NOT NULL UNIQUE,
                        phone TEXT NOT NULL DEFAULT '',
                        email TEXT NOT NULL DEFAULT ''
                    )
                )sql"),
                QStringLiteral(R"sql(
                    CREATE TABLE IF NOT EXISTS jobs (
                        id INTEGER PRIMARY KEY,
                        client TEXT NOT NULL,
                        address TEXT NOT NULL,
                        visit_date TEXT NOT NULL,
                        status TEXT NOT NULL CHECK (status IN ('pending', 'in_progress', 'done')),
                        x REAL NOT NULL,
                        y REAL NOT NULL,
                        client_id INTEGER REFERENCES clients(id)
                    )
                )sql"),
                QStringLiteral(R"sql(
                    CREATE TABLE IF NOT EXISTS client_notes (
                        id INTEGER PRIMARY KEY,
                        client_id INTEGER NOT NULL REFERENCES clients(id),
                        body TEXT NOT NULL,
                        created_at TEXT NOT NULL
                    )
                )sql"),
                QStringLiteral("CREATE INDEX IF NOT EXISTS client_notes_by_client ON client_notes (client_id, created_at DESC, id DESC)")})
        {
            if(!query.exec(statement))
            {
                error = QStringLiteral("Не удалось создать таблицы CRM: %1").arg(query.lastError().text());
                return false;
            }
        }

        if(!query.exec(QStringLiteral("PRAGMA table_info(jobs)")))
        {
            error = QStringLiteral("Не удалось проверить схему заявок: %1").arg(query.lastError().text());
            return false;
        }

        bool has_client_id = false;
        while(query.next())
        {
            if(query.value(1).toString() == u"client_id")
            {
                has_client_id = true;
                break;
            }
        }
        if(query.lastError().isValid())
        {
            error = QStringLiteral("Не удалось проверить схему заявок: %1").arg(query.lastError().text());
            return false;
        }
        query.finish();

        if(!has_client_id && !query.exec(QStringLiteral("ALTER TABLE jobs ADD COLUMN client_id INTEGER REFERENCES clients(id)")))
        {
            error = QStringLiteral("Не удалось обновить таблицу заявок: %1").arg(query.lastError().text());
            return false;
        }
        if(!query.exec(QStringLiteral(R"sql(
            INSERT INTO clients (name)
            SELECT DISTINCT trim(client) FROM jobs WHERE client_id IS NULL
            ON CONFLICT(name) DO NOTHING
        )sql")) || !query.exec(QStringLiteral(R"sql(
            UPDATE jobs SET client_id = (SELECT id FROM clients WHERE name = trim(jobs.client))
            WHERE client_id IS NULL
        )sql")))
        {
            error = QStringLiteral("Не удалось перенести клиентов из существующих заявок: %1").arg(query.lastError().text());
            return false;
        }

        if(!db.commit())
        {
            error = QStringLiteral("Не удалось сохранить схему CRM: %1").arg(db.lastError().text());
            return false;
        }
        rollback.dismiss();

        return true;
    }

    std::vector<Job>
    load_jobs(QSqlDatabase &db, QString &error)
    {
        error.clear();
        QSqlQuery query(db);
        query.setForwardOnly(true);
        if(!query.exec(QStringLiteral(R"sql(
            SELECT jobs.id, coalesce(clients.name, jobs.client), jobs.address, jobs.visit_date,
                   jobs.status, jobs.x, jobs.y, jobs.client_id
            FROM jobs LEFT JOIN clients ON clients.id = jobs.client_id
            ORDER BY jobs.id
        )sql")))
        {
            error = QStringLiteral("Не удалось прочитать заявки: %1").arg(query.lastError().text());
            return {};
        }

        std::vector<Job> jobs;
        while(query.next())
        {
            const auto id = query.value(0).toLongLong();
            const auto date = QDate::fromString(query.value(3).toString(), Qt::ISODate);
            const auto status = parse_status(query.value(4).toString());
            if(!date.isValid() || !status)
            {
                error = QStringLiteral("У заявки №%1 в базе неверная дата или статус.").arg(id);
                return {};
            }

            jobs.push_back(Job{id, query.value(1).toString(), query.value(2).toString(), date, *status,
                               query.value(5).toDouble(), query.value(6).toDouble(), query.value(7).toLongLong()});
        }
        if(query.lastError().isValid())
        {
            error = QStringLiteral("Не удалось прочитать заявки: %1").arg(query.lastError().text());
            return {};
        }

        return jobs;
    }

    bool
    save_job(QSqlDatabase &db, Job &job, QString &error)
    {
        error = validation_error(job);
        if(!error.isEmpty())
        {
            return false;
        }
        if(!db.transaction())
        {
            error = QStringLiteral("Не удалось начать сохранение заявки: %1").arg(db.lastError().text());
            return false;
        }
        auto rollback = qScopeGuard([&db] { db.rollback(); });

        Job staged = job;
        if(!resolve_job_client(db, staged, error))
        {
            return false;
        }

        const bool is_new = staged.id == 0;
        const auto update_job_sql = QStringLiteral(
            "UPDATE jobs SET client = :client, client_id = :client_id, address = :address, visit_date = :visit_date, "
            "status = :status, x = :x, y = :y WHERE id = :id");
        QSqlQuery query(db);
        if(!query.prepare(is_new ? insert_job_sql : update_job_sql))
        {
            error = QStringLiteral("Не удалось подготовить сохранение заявки: %1").arg(query.lastError().text());
            return false;
        }

        bind_job(query, staged);
        if(!is_new)
        {
            query.bindValue(QStringLiteral(":id"), static_cast<qlonglong>(staged.id));
        }
        if(!query.exec())
        {
            error = QStringLiteral("Не удалось сохранить заявку: %1").arg(query.lastError().text());
            return false;
        }
        if(is_new)
        {
            staged.id = query.lastInsertId().toLongLong();
        }
        else if(query.numRowsAffected() == 0)
        {
            error = QStringLiteral("Заявка №%1 отсутствует в базе.").arg(staged.id);
            return false;
        }

        query.finish();
        if(!db.commit())
        {
            error = QStringLiteral("Не удалось сохранить заявку: %1").arg(db.lastError().text());
            return false;
        }
        rollback.dismiss();
        job = std::move(staged);

        return true;
    }

    bool
    import_jobs(QSqlDatabase &db, QIODevice &input, qsizetype &imported_count, QString &error)
    {
        error.clear();
        imported_count = 0;

        std::vector<Job> jobs;
        if(!read_csv(input, jobs, error))
        {
            return false;
        }
        if(!db.transaction())
        {
            error = QStringLiteral("Не удалось начать импорт: %1").arg(db.lastError().text());
            return false;
        }
        auto rollback = qScopeGuard([&db] { db.rollback(); });

        QSqlQuery query(db);
        if(!query.prepare(insert_job_sql))
        {
            error = QStringLiteral("Не удалось подготовить импорт: %1").arg(query.lastError().text());
            return false;
        }

        for(Job &job : jobs)
        {
            if(!resolve_job_client(db, job, error))
            {
                return false;
            }
            bind_job(query, job);
            if(!query.exec())
            {
                error = QStringLiteral("Не удалось импортировать заявку: %1").arg(query.lastError().text());
                return false;
            }
        }
        query.finish();
        if(!db.commit())
        {
            error = QStringLiteral("Не удалось сохранить импорт: %1").arg(db.lastError().text());
            return false;
        }
        rollback.dismiss();

        imported_count = static_cast<qsizetype>(jobs.size());
        return true;
    }

    std::vector<Client>
    load_clients(QSqlDatabase &db, QString &error)
    {
        error.clear();
        QSqlQuery query(db);
        query.setForwardOnly(true);
        if(!query.exec(QStringLiteral("SELECT id, name, phone, email FROM clients ORDER BY name, id")))
        {
            error = QStringLiteral("Не удалось загрузить клиентов: %1").arg(query.lastError().text());
            return {};
        }

        std::vector<Client> clients;
        while(query.next())
        {
            clients.push_back({query.value(0).toLongLong(), query.value(1).toString(),
                               query.value(2).toString(), query.value(3).toString()});
        }
        if(query.lastError().isValid())
        {
            error = QStringLiteral("Не удалось загрузить клиентов: %1").arg(query.lastError().text());
            return {};
        }

        return clients;
    }

    bool
    save_client(QSqlDatabase &db, Client &client, QString &error)
    {
        error.clear();
        const QString name = client.name.trimmed();
        if(name.isEmpty())
        {
            error = QStringLiteral("Введите имя или название клиента.");
            return false;
        }

        const bool is_new = client.id == 0;
        QSqlQuery query(db);
        if(!query.prepare(is_new ? QStringLiteral("INSERT INTO clients (name, phone, email) VALUES (:name, :phone, :email)")
                                 : QStringLiteral("UPDATE clients SET name = :name, phone = :phone, email = :email WHERE id = :id")))
        {
            error = QStringLiteral("Не удалось подготовить сохранение клиента: %1").arg(query.lastError().text());
            return false;
        }

        const QString phone = client.phone.trimmed();
        const QString email = client.email.trimmed();
        query.bindValue(QStringLiteral(":name"), name);
        query.bindValue(QStringLiteral(":phone"), phone.isNull() ? QStringLiteral("") : phone);
        query.bindValue(QStringLiteral(":email"), email.isNull() ? QStringLiteral("") : email);
        if(!is_new)
        {
            query.bindValue(QStringLiteral(":id"), static_cast<qlonglong>(client.id));
        }
        if(!query.exec())
        {
            error = QStringLiteral("Не удалось сохранить клиента: %1").arg(query.lastError().text());
            return false;
        }
        if(!is_new && query.numRowsAffected() == 0)
        {
            error = QStringLiteral("Клиент отсутствует в базе.");
            return false;
        }

        if(is_new)
        {
            client.id = query.lastInsertId().toLongLong();
        }
        client.name = name;
        client.phone = phone;
        client.email = email;

        return true;
    }

    std::vector<Client_Note>
    load_client_notes(QSqlDatabase &db, std::int64_t client_id, QString &error)
    {
        error.clear();
        QSqlQuery query(db);
        query.setForwardOnly(true);
        if(!query.prepare(QStringLiteral(R"sql(
            SELECT id, client_id, body, created_at FROM client_notes
            WHERE client_id = :client_id ORDER BY created_at DESC, id DESC
        )sql")))
        {
            error = QStringLiteral("Не удалось подготовить чтение заметок: %1").arg(query.lastError().text());
            return {};
        }
        query.bindValue(QStringLiteral(":client_id"), static_cast<qlonglong>(client_id));
        if(!query.exec())
        {
            error = QStringLiteral("Не удалось загрузить заметки: %1").arg(query.lastError().text());
            return {};
        }

        std::vector<Client_Note> notes;
        while(query.next())
        {
            const QDateTime created_at = QDateTime::fromString(query.value(3).toString(), Qt::ISODateWithMs);
            notes.push_back({query.value(0).toLongLong(), query.value(1).toLongLong(), query.value(2).toString(), created_at});
        }
        if(query.lastError().isValid())
        {
            error = QStringLiteral("Не удалось загрузить заметки: %1").arg(query.lastError().text());
            return {};
        }

        return notes;
    }

    bool
    save_client_note(QSqlDatabase &db, Client_Note &note, QString &error)
    {
        error.clear();
        if(note.client_id == 0 || note.text.trimmed().isEmpty())
        {
            error = QStringLiteral("Выберите клиента и введите текст заметки.");
            return false;
        }

        const bool is_new = note.id == 0;
        QSqlQuery query(db);
        if(!query.prepare(is_new
                ? QStringLiteral("INSERT INTO client_notes (client_id, body, created_at) VALUES (:client_id, :body, :created_at)")
                : QStringLiteral("UPDATE client_notes SET body = :body WHERE id = :id AND client_id = :client_id")))
        {
            error = QStringLiteral("Не удалось подготовить сохранение заметки: %1").arg(query.lastError().text());
            return false;
        }
        query.bindValue(QStringLiteral(":client_id"), static_cast<qlonglong>(note.client_id));
        query.bindValue(QStringLiteral(":body"), note.text);

        QDateTime created_at = note.created_at;
        if(is_new)
        {
            created_at = created_at.isValid() ? created_at.toUTC() : QDateTime::currentDateTimeUtc();
            query.bindValue(QStringLiteral(":created_at"), created_at.toString(Qt::ISODateWithMs));
        }
        else
        {
            query.bindValue(QStringLiteral(":id"), static_cast<qlonglong>(note.id));
        }
        if(!query.exec())
        {
            error = QStringLiteral("Не удалось сохранить заметку: %1").arg(query.lastError().text());
            return false;
        }
        if(!is_new && query.numRowsAffected() == 0)
        {
            error = QStringLiteral("Заметка отсутствует у выбранного клиента.");
            return false;
        }

        if(is_new)
        {
            note.id = query.lastInsertId().toLongLong();
            note.created_at = created_at;
        }

        return true;
    }
}
