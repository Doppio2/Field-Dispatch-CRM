#include "dashboard.h"

#include "storage.h"

#include <QBrush>
#include <QColor>
#include <QDate>
#include <QFont>
#include <QGraphicsPathItem>
#include <QGraphicsScene>
#include <QGraphicsSimpleTextItem>
#include <QGraphicsView>
#include <QHBoxLayout>
#include <QLabel>
#include <QLocale>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QStringList>
#include <QVBoxLayout>
#include <QWidget>

#include <algorithm>
#include <array>

namespace dispatch
{
namespace
{
constexpr std::size_t week_length = 7;
constexpr QRectF activity_bounds(0, 0, 450, 232);
constexpr QRectF status_bounds(0, 0, 216, 232);

const QLocale dashboard_locale(QLocale::Russian, QLocale::Russia);
const QColor text_color(QStringLiteral("#e6eff3"));
const QColor muted_color(QStringLiteral("#aebfc8"));
const QColor accent_color(QStringLiteral("#79e0cc"));

struct Status_Chart_Row
{
    Job_Status status;
    QString title;
    QColor color;
};

const std::array status_rows{
    Status_Chart_Row{Job_Status::pending, QStringLiteral("Новые"), QColor(QStringLiteral("#9eb5ff"))},
    Status_Chart_Row{Job_Status::in_progress, QStringLiteral("В работе"), QColor(QStringLiteral("#f5bd82"))},
    Status_Chart_Row{Job_Status::done, QStringLiteral("Выполнены"), accent_color},
};

struct Dashboard_Data
{
    QDate last_date;
    std::array<std::size_t, week_length> days{};
    std::array<std::size_t, status_rows.size()> statuses{};
};

const QString dashboard_style = QStringLiteral(R"(
    QWidget#dashboardCard { background: #1b2831; border: 1px solid #34454f; border-radius: 9px; }
    QWidget#dashboardCard QLabel { background: transparent; }
    QLabel#dashboardCaption { color: #aebfc8; }
    QLabel#dashboardValue { font-size: 28px; font-weight: 650; color: #e6eff3; }
    QLabel#dashboardTitle { font-size: 17px; font-weight: 650; }
    QGraphicsView#dashboardChart { background: #17232b; border: 1px solid #34454f; border-radius: 5px; }
)");

QString
count_text(std::size_t count)
{
    return dashboard_locale.toString(static_cast<qulonglong>(count));
}

Dashboard_Data
summarize_jobs(std::span<const Job> jobs)
{
    Dashboard_Data data;
    for(const Job &job : jobs)
    {
        if(job.date.isValid() && (!data.last_date.isValid() || job.date > data.last_date))
        {
            data.last_date = job.date;
        }

        const auto status = std::ranges::find(status_rows, job.status, &Status_Chart_Row::status);
        if(status != status_rows.end())
        {
            ++data.statuses[static_cast<std::size_t>(status - status_rows.begin())];
        }
    }

    if(data.last_date.isValid())
    {
        const QDate first_date = data.last_date.addDays(1 - static_cast<qint64>(week_length));
        for(const Job &job : jobs)
        {
            if(job.date.isValid() && job.date >= first_date && job.date <= data.last_date)
            {
                ++data.days[static_cast<std::size_t>(first_date.daysTo(job.date))];
            }
        }
    }

    return data;
}

QGraphicsSimpleTextItem *
chart_label(QGraphicsScene &scene, const QString &text, const QColor &color, int pixel_size,
            QFont::Weight weight = QFont::Normal)
{
    auto *label = scene.addSimpleText(text);
    QFont font = label->font();
    font.setPixelSize(pixel_size);
    font.setWeight(weight);
    label->setFont(font);
    label->setBrush(color);

    return label;
}

void
center_label(QGraphicsSimpleTextItem &label, qreal x, qreal y)
{
    label.setPos(x - label.boundingRect().width()/2, y);
}

void
draw_activity(QGraphicsView &chart, const Dashboard_Data &data)
{
    QGraphicsScene &scene = *chart.scene();
    scene.clear();

    if(!data.last_date.isValid())
    {
        const auto text = QStringLiteral("Даты выездов появятся после добавления заявок");
        auto *label = chart_label(scene, text, muted_color, 13);
        center_label(*label, activity_bounds.center().x(), activity_bounds.center().y() - 8);
        chart.setAccessibleDescription(text);
        return;
    }

    constexpr QRectF plot(47, 25, 383, 165);
    constexpr std::size_t grid_rows = 4;
    const auto peak = *std::ranges::max_element(data.days);
    const auto scale_step = std::max<std::size_t>(1, (peak + grid_rows - 1)/grid_rows);
    const double maximum = static_cast<double>(scale_step*grid_rows);
    const QPen grid(QColor(QStringLiteral("#34454f")));

    for(std::size_t i = 0;
        i <= grid_rows;
        ++i)
    {
        const qreal y = plot.bottom() - plot.height()*static_cast<qreal>(i)/grid_rows;
        scene.addLine(plot.left(), y, plot.right(), y, grid);
        auto *label = chart_label(scene, count_text(scale_step*i), muted_color, 11);
        label->setPos(plot.left() - label->boundingRect().width() - 9, y - 7);
    }

    const QDate first_date = data.last_date.addDays(1 - static_cast<qint64>(week_length));
    const qreal column = plot.width()/week_length;
    QStringList description;
    for(std::size_t i = 0;
        i < week_length;
        ++i)
    {
        const QDate date = first_date.addDays(static_cast<qint64>(i));
        const qreal center = plot.left() + column*(static_cast<qreal>(i) + 0.5);
        auto *day = chart_label(scene, dashboard_locale.toString(date, QStringLiteral("dd.MM")), muted_color, 11);
        center_label(*day, center, plot.bottom() + 10);

        const std::size_t count = data.days[i];
        const auto tooltip = QStringLiteral("%1 — %2").arg(
            dashboard_locale.toString(date, QStringLiteral("dd.MM.yyyy")), count_text(count));
        description.append(tooltip);
        day->setToolTip(tooltip);
        if(count == 0)
        {
            continue;
        }

        const qreal bar_height = plot.height()*static_cast<qreal>(count)/maximum;
        QPainterPath bar;
        bar.addRoundedRect(QRectF(center - 13, plot.bottom() - bar_height, 26, bar_height), 3, 3);
        auto *column_item = scene.addPath(bar, Qt::NoPen, QBrush(accent_color));
        column_item->setToolTip(tooltip);
        auto *amount = chart_label(scene, count_text(count), text_color, 12, QFont::DemiBold);
        center_label(*amount, center, plot.bottom() - bar_height - 19);
    }

    chart.setAccessibleDescription(description.join(QLatin1StringView(", ")));
}

void
draw_statuses(QGraphicsView &chart, const Dashboard_Data &data, std::size_t total)
{
    QGraphicsScene &scene = *chart.scene();
    scene.clear();
    constexpr QRectF ring(54, 11, 108, 108);
    constexpr qreal stroke = 14;
    scene.addEllipse(ring, QPen(QColor(QStringLiteral("#34454f")), stroke));

    qreal angle = 90;
    QStringList description;
    for(std::size_t i = 0;
        i < status_rows.size();
        ++i)
    {
        const Status_Chart_Row &status = status_rows[i];
        const auto count = data.statuses[i];
        const auto tooltip = QStringLiteral("%1 — %2").arg(status.title, count_text(count));
        description.append(tooltip);
        if(count > 0)
        {
            const qreal sweep = -360.0*static_cast<qreal>(count)/static_cast<qreal>(total);
            QPainterPath segment;
            segment.arcMoveTo(ring, angle);
            segment.arcTo(ring, angle, sweep);
            scene.addPath(segment, QPen(status.color, stroke, Qt::SolidLine, Qt::FlatCap))->setToolTip(tooltip);
            angle += sweep;
        }

        const auto y = 144 + static_cast<qreal>(i)*26;
        scene.addEllipse(17, y + 5, 8, 8, Qt::NoPen, status.color);
        chart_label(scene, status.title, muted_color, 13)->setPos(33, y);
        auto *value = chart_label(scene, count_text(count), text_color, 13, QFont::DemiBold);
        value->setPos(status_bounds.right() - 17 - value->boundingRect().width(), y);
    }

    auto *amount = chart_label(scene, count_text(total), text_color, 25, QFont::DemiBold);
    center_label(*amount, ring.center().x(), 41);
    auto *caption = chart_label(scene, QStringLiteral("всего"), muted_color, 12);
    center_label(*caption, ring.center().x(), 75);
    chart.setAccessibleDescription(description.join(QLatin1StringView(", ")));
}

QVBoxLayout *
add_card(QHBoxLayout &row, int stretch)
{
    auto *card = new QWidget;
    card->setObjectName(QStringLiteral("dashboardCard"));
    auto *content = new QVBoxLayout(card);
    content->setContentsMargins(16, 12, 16, 16);
    content->setSpacing(6);
    row.addWidget(card, stretch);

    return content;
}

QLabel *
add_label(QVBoxLayout &card, const QString &text, const QString &style_name)
{
    auto *label = new QLabel(text);
    label->setObjectName(style_name);
    card.addWidget(label);

    return label;
}

QLabel *
add_metric(QHBoxLayout &row, const QString &title)
{
    auto *card = add_card(row, 1);
    add_label(*card, title, QStringLiteral("dashboardCaption"));

    return add_label(*card, QString(), QStringLiteral("dashboardValue"));
}

QGraphicsView *
add_chart(QVBoxLayout &card, const QRectF &bounds, const QString &name)
{
    auto *chart = new QGraphicsView;
    chart->setObjectName(QStringLiteral("dashboardChart"));
    chart->setAccessibleName(name);
    chart->setScene(new QGraphicsScene(bounds, chart));
    chart->setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing);
    chart->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    chart->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    chart->setMinimumSize(static_cast<int>(bounds.width()) + 2, static_cast<int>(bounds.height()) + 2);
    card.addWidget(chart, 1);

    return chart;
}
}

Dashboard_Page
build_dashboard(QWidget *parent)
{
    Dashboard_Page page;
    page.widget = new QWidget(parent);
    page.widget->setStyleSheet(dashboard_style);
    auto *layout = new QVBoxLayout(page.widget);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(12);

    auto *metrics = new QHBoxLayout;
    metrics->setSpacing(12);
    page.client_count = add_metric(*metrics, QStringLiteral("Клиенты"));
    page.job_count = add_metric(*metrics, QStringLiteral("Всего заявок"));
    page.open_count = add_metric(*metrics, QStringLiteral("Открытые заявки"));
    page.completion = add_metric(*metrics, QStringLiteral("Доля выполненных"));
    page.completion->setStyleSheet(QStringLiteral("color: #79e0cc"));
    layout->addLayout(metrics);

    auto *charts = new QHBoxLayout;
    charts->setSpacing(12);
    auto *activity = add_card(*charts, 3);
    add_label(*activity, QStringLiteral("Выезды по дням"), QStringLiteral("dashboardTitle"));
    page.activity_period = add_label(*activity, QString(), QStringLiteral("dashboardCaption"));
    page.activity_chart = add_chart(*activity, activity_bounds, QStringLiteral("Количество выездов по дням"));

    auto *statuses = add_card(*charts, 2);
    add_label(*statuses, QStringLiteral("Статусы заявок"), QStringLiteral("dashboardTitle"));
    add_label(*statuses, QStringLiteral("За всё время"), QStringLiteral("dashboardCaption"));
    page.status_chart = add_chart(*statuses, status_bounds, QStringLiteral("Распределение заявок по статусам"));
    layout->addLayout(charts, 1);

    return page;
}

void
update_dashboard(Dashboard_Page &page, std::span<const Job> jobs, std::size_t client_count)
{
    const Dashboard_Data data = summarize_jobs(jobs);
    const auto done = data.statuses.back();
    page.client_count->setText(count_text(client_count));
    page.job_count->setText(count_text(jobs.size()));
    page.open_count->setText(count_text(jobs.size() - done));
    const auto completion = jobs.empty() ? QStringLiteral("—") :
        dashboard_locale.toString(100.0*static_cast<double>(done)/static_cast<double>(jobs.size()), 'f', 0)
            + QLatin1StringView(" %");
    page.completion->setText(completion);

    const QDate first_date = data.last_date.addDays(1 - static_cast<qint64>(week_length));
    const auto period = data.last_date.isValid() ? QStringLiteral("%1 — %2 · Даты выездов").arg(
        dashboard_locale.toString(first_date, QStringLiteral("dd.MM.yyyy")),
        dashboard_locale.toString(data.last_date, QStringLiteral("dd.MM.yyyy"))) :
        QStringLiteral("Даты выездов");
    page.activity_period->setText(period);
    draw_activity(*page.activity_chart, data);
    draw_statuses(*page.status_chart, data, jobs.size());
}
}
