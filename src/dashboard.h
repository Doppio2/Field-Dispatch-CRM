#pragma once

#include <cstddef>
#include <span>

class QGraphicsView;
class QLabel;
class QWidget;

namespace dispatch
{
struct Job;

struct Dashboard_Page
{
    QWidget *widget = nullptr;
    QLabel *client_count = nullptr;
    QLabel *job_count = nullptr;
    QLabel *open_count = nullptr;
    QLabel *completion = nullptr;
    QLabel *activity_period = nullptr;
    QGraphicsView *activity_chart = nullptr;
    QGraphicsView *status_chart = nullptr;
};

Dashboard_Page build_dashboard(QWidget *parent);
void update_dashboard(Dashboard_Page &page, std::span<const Job> jobs, std::size_t client_count);
}
