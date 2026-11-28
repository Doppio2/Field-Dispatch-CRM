#pragma once

#include <cstdint>
#include <functional>
#include <span>
#include <vector>

class QLabel;
class QSqlDatabase;
class QStandardItemModel;
class QTableView;
class QWidget;

namespace dispatch
{
    struct Client;
    struct Job;

    struct Clients_Page
    {
        QWidget *widget = nullptr;
        QTableView *table = nullptr;
        QStandardItemModel *model = nullptr;
        QLabel *summary = nullptr;
    };

    Clients_Page build_clients_page(QWidget *parent, QSqlDatabase &db,
                                    const std::vector<Job> &jobs, std::function<void()> changed,
                                    std::function<void(std::int64_t)> open_job);
    void reload_clients_page(Clients_Page &page, std::span<const Client> clients);
}
