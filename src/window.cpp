#include "window.h"

#include "clients_page.h"
#include "dashboard.h"
#include "job_status_label.h"
#include "map.h"
#include "storage.h"

#include <QApplication>
#include <QBoxLayout>
#include <QButtonGroup>
#include <QComboBox>
#include <QDateEdit>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileDialog>
#include <QFormLayout>
#include <QFutureWatcher>
#include <QGraphicsScene>
#include <QGraphicsView>
#include <QHeaderView>
#include <QItemSelectionModel>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QMainWindow>
#include <QMessageBox>
#include <QPainter>
#include <QPushButton>
#include <QSet>
#include <QSignalBlocker>
#include <QSortFilterProxyModel>
#include <QSqlDatabase>
#include <QSqlError>
#include <QStackedWidget>
#include <QStandardItemModel>
#include <QStatusBar>
#include <QTableView>
#include <QTimer>
#include <QWindow>
#include <QtConcurrentRun>

#include <algorithm>
#include <functional>
#include <optional>
#include <set>
#include <utility>

namespace dispatch
{
namespace
{
constexpr std::size_t max_route_visits = 300;
constexpr int job_id_role = Qt::UserRole + 1;

struct Window_State
{
    QFutureWatcher<Route_Result> watcher;
    QSqlDatabase *db = nullptr;
    QComboBox *date_filter = nullptr;
    QComboBox *status_filter = nullptr;
    QStandardItemModel *model = nullptr;
    QTableView *table = nullptr;
    QGraphicsView *map = nullptr;
    QLabel *job_count = nullptr;
    QLabel *route_hint = nullptr;
    QLabel *route_metrics = nullptr;
    QPushButton *demo_button = nullptr;
    QPushButton *edit_button = nullptr;
    QPushButton *optimize_button = nullptr;
    Dashboard_Page dashboard;
    Clients_Page clients_page;
    std::vector<Client> clients;
    std::vector<Job> jobs;
    std::vector<Visit_Point> visits;
    std::optional<Route_Result> route;
    bool calculating = false;
    bool result_current = false;
    QMainWindow window; // Destroy the widget tree before the state used by its callbacks.
};

const QString window_style = QStringLiteral(R"(
    QWidget { color: #e6eff3; background-color: #131d24; font-size: 14px; }
    QWidget#panel, QWidget#navigation { background: #1b2831; }
    QWidget#panel { border: 1px solid #34454f; border-radius: 9px; }
    QWidget#navigation { border-right: 1px solid #34454f; }
    QWidget#navigation QLabel, QWidget#panel QLabel { background: transparent; }
    QLabel#brand { color: #79e0cc; font-size: 21px; font-weight: 700; }
    QLabel#appTitle { font-size: 25px; font-weight: 650; }
    QLabel#panelTitle { font-size: 17px; font-weight: 650; }
    QLabel#secondary, QStatusBar { color: #aebfc8; }
    QLabel#metrics { color: #79e0cc; font-weight: 600; }
    QLabel#legend { color: #e9aa68; }
    QPushButton, QComboBox, QLineEdit, QDateEdit, QDoubleSpinBox {
        background: #24343f; border: 1px solid #455a66; border-radius: 5px;
        padding: 6px 9px; min-height: 20px;
    }
    QPushButton:hover { background: #314856; }
    QPushButton:focus, QComboBox:focus, QLineEdit:focus, QDateEdit:focus,
    QDoubleSpinBox:focus { border-color: #79e0cc; }
    QPushButton:disabled { background: #24313a; color: #8497a2; border-color: #394951; }
    QPushButton#navigationButton { text-align: left; padding: 9px 11px; border-color: transparent; background: transparent; }
    QPushButton#navigationButton:hover { background: #314856; }
    QPushButton#navigationButton:checked { background: #25434a; color: #a8f0e1; font-weight: 650; }
    QPushButton#navigationButton:focus { border-color: #79e0cc; }
    QPushButton#primary:enabled { background: #79e0cc; color: #112a28; font-weight: 650; }
    QPushButton#primary:hover { background: #9bf0df; }
    QPushButton#primary:focus { border-color: #edf8f6; }
    QTableView, QGraphicsView {
        background: #17232b; alternate-background-color: #1b2932; border: 1px solid #34454f;
        gridline-color: #34454f; selection-background-color: #315a5d; selection-color: #f3fffd;
    }
    QHeaderView::section {
        background: #24343f; color: #c8d8df; border: 0; border-bottom: 1px solid #455a66;
        padding: 7px;
    }
    QComboBox QAbstractItemView { background: #24343f; selection-background-color: #315a5d; }
    QScrollBar:vertical { width: 10px; background: #17232b; border: 0; }
    QScrollBar::handle:vertical { min-height: 24px; background: #475d69; border-radius: 4px; margin: 1px; }
    QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0; }
    QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical { background: transparent; }
    QToolTip { background: #24343f; color: #e6eff3; border: 1px solid #455a66; }
)");

void
add_status_options(QComboBox &combo)
{
    for(Job_Status status : {Job_Status::pending, Job_Status::in_progress, Job_Status::done})
    {
        combo.addItem(job_status_label(status), static_cast<int>(status));
    }
}

void
show_error(QWidget &parent, const QString &error)
{
    QMessageBox::warning(&parent, QStringLiteral("Ошибка"), error);
}

void
render_route(Window_State &state)
{
    const bool has_date = state.date_filter->currentData().toDate().isValid();
    state.optimize_button->setEnabled(has_date && !state.calculating && !state.visits.empty() &&
                                      state.visits.size() <= max_route_visits);
    if(state.calculating)
    {
        state.route_hint->setText(QStringLiteral("Рассчитываем маршрут…"));
    }
    else if(!has_date)
    {
        state.route_hint->setText(QStringLiteral("Выберите дату выездов."));
    }
    else if(state.visits.empty())
    {
        state.route_hint->setText(QStringLiteral("На этот день нет заявок по выбранному фильтру."));
    }
    else if(state.visits.size() > max_route_visits)
    {
        state.route_hint->setText(QStringLiteral("Выберите до %1 заявок для расчёта.").arg(max_route_visits));
    }
    else
    {
        state.route_hint->setText(QStringLiteral("Визитов: %1 · Старт и финиш на базе").arg(state.visits.size()));
    }

    if(state.route)
    {
        const Route_Result &result = *state.route;
        const QLocale locale;
        const double difference = result.original_length - result.optimized_length;
        state.route_metrics->setText(QStringLiteral("%1 → %2 км   ·   Экономия %3 км   ·   %4 мс")
                                     .arg(locale.toString(result.original_length, 'f', 2),
                                          locale.toString(result.optimized_length, 'f', 2),
                                          locale.toString(difference, 'f', 2),
                                          locale.toString(result.elapsed_ms, 'f', 2)));
    }
    else
    {
        state.route_metrics->setText(QStringLiteral("Длина маршрута появится после расчёта"));
    }

    const std::span<const Visit_Point> displayed_visits = state.visits.size() <= max_route_visits
        ? std::span<const Visit_Point>(state.visits) : std::span<const Visit_Point>();
    draw_route_map(*state.map, displayed_visits, state.route ? &*state.route : nullptr);
}

void
refresh_visits(Window_State &state)
{
    const QModelIndexList selected_rows = state.table->selectionModel()->selectedRows();
    state.edit_button->setEnabled(selected_rows.size() == 1);
    state.result_current = false;
    state.route.reset();
    state.visits.clear();

    const QDate date = state.date_filter->currentData().toDate();
    if(date.isValid())
    {
        QSet<qint64> selected_ids;
        for(const QModelIndex &index : selected_rows)
        {
            selected_ids.insert(index.data(job_id_role).toLongLong());
        }

        const int status = state.status_filter->currentData().toInt();
        for(const Job &job : state.jobs)
        {
            if(job.date == date && (status < 0 || status == static_cast<int>(job.status)) &&
               (selected_ids.isEmpty() || selected_ids.contains(job.id)))
            {
                state.visits.push_back({job.id, job.x, job.y});
            }
        }
    }

    render_route(state);
}

void
refresh_table(Window_State &state)
{
    const QSignalBlocker selection_blocker(state.table->selectionModel());
    const QDate date = state.date_filter->currentData().toDate();
    const int status = state.status_filter->currentData().toInt();
    state.table->clearSelection();
    state.model->removeRows(0, state.model->rowCount());

    for(const Job &job : state.jobs)
    {
        if((date.isValid() && job.date != date) || (status >= 0 && status != static_cast<int>(job.status)))
        {
            continue;
        }

        auto *date_item = new QStandardItem;
        date_item->setData(job.date, Qt::DisplayRole);
        date_item->setData(QVariant::fromValue<qint64>(job.id), job_id_role);
        state.model->appendRow({date_item, new QStandardItem(job.client),
                                new QStandardItem(job.address), new QStandardItem(job_status_label(job.status))});
    }

    if(state.jobs.empty())
    {
        state.job_count->setText(QStringLiteral("Загрузите демоданные или создайте заявку."));
    }
    else
    {
        state.job_count->setText(QStringLiteral("Заявок в списке: %1").arg(state.model->rowCount()));
    }

    refresh_visits(state);
}

void
reload_views(Window_State &state, QDate preferred_date)
{
    QString error;
    std::vector<Job> jobs = load_jobs(*state.db, error);
    if(!error.isEmpty())
    {
        show_error(state.window, error);
        return;
    }

    std::vector<Client> clients = load_clients(*state.db, error);
    if(!error.isEmpty())
    {
        show_error(state.window, error);
        return;
    }

    state.jobs = std::move(jobs);
    state.clients = std::move(clients);
    state.demo_button->setVisible(state.jobs.empty() && state.clients.empty());
    update_dashboard(state.dashboard, state.jobs, state.clients.size());
    reload_clients_page(state.clients_page, state.clients);
    std::set<QDate, std::greater<>> dates;
    for(const Job &job : state.jobs)
    {
        dates.insert(job.date);
    }

    const QSignalBlocker blocker(state.date_filter);
    state.date_filter->clear();
    state.date_filter->addItem(QStringLiteral("Все даты"), QDate());
    for(QDate date : dates)
    {
        state.date_filter->addItem(QLocale().toString(date, QStringLiteral("dd.MM.yyyy")), date);
    }

    const int date_index = state.date_filter->findData(preferred_date);
    state.date_filter->setCurrentIndex(date_index >= 0 ? date_index : (dates.empty() ? 0 : 1));
    refresh_table(state);
}

bool
add_demo_notes(QSqlDatabase &db, QString &error)
{
    auto clients = load_clients(db, error);
    if(!error.isEmpty())
    {
        return false;
    }

    if(!db.transaction())
    {
        error = db.lastError().text();
        return false;
    }

    struct Demo_Contact
    {
        const char16_t *name;
        const char16_t *email;
        const char16_t *note;
    };
    constexpr Demo_Contact examples[] = {
        {u"Алёна Козлова", u"alyona@example.com", u"Позвонить утром и подтвердить время визита."},
        {u"Анна Смирнова", u"anna@example.com", u"Въезд со двора. Клиент предпочитает связь по почте."},
        {u"Мастерская «Маяк»", u"mayak@example.com", u"Согласовать диагностику с администратором."},
    };
    for(const auto &example : examples)
    {
        const auto client = std::ranges::find_if(clients, [&example](const Client &record)
        {
            return record.name == QStringView(example.name);
        });
        if(client == clients.end())
        {
            continue;
        }

        client->email = QString::fromUtf16(example.email);
        Client_Note note{0, client->id, QString::fromUtf16(example.note), {}};
        if(!save_client(db, *client, error) || !save_client_note(db, note, error))
        {
            db.rollback();
            return false;
        }
    }

    if(!db.commit())
    {
        error = db.lastError().text();
        db.rollback();
        return false;
    }

    return true;
}

void
read_import(Window_State &state, const QString &file_name, QDate preferred_date, bool demo = false)
{
    if(file_name.isEmpty())
    {
        return;
    }

    QFile input(file_name);
    if(!input.open(QIODevice::ReadOnly))
    {
        show_error(state.window, QStringLiteral("Не удалось открыть CSV. %1").arg(input.errorString()));
        return;
    }

    QString error;
    qsizetype imported_count = 0;
    if(!import_jobs(*state.db, input, imported_count, error))
    {
        show_error(state.window, error);
        return;
    }

    if(demo && !add_demo_notes(*state.db, error))
    {
        show_error(state.window, QStringLiteral("Заявки загружены. Не удалось добавить примеры заметок: %1").arg(error));
    }

    reload_views(state, preferred_date);
    state.window.statusBar()->showMessage(QStringLiteral("Импортировано заявок: %1").arg(imported_count), 6000);
}

void
edit_job(Window_State &state, Job job)
{
    QDialog dialog(&state.window);
    dialog.setWindowTitle(job.id ? QStringLiteral("Карточка заявки") : QStringLiteral("Новая заявка"));
    dialog.setMinimumWidth(410);
    auto *form = new QFormLayout(&dialog);
    auto *client = new QComboBox(&dialog);
    auto *address = new QLineEdit(job.address, &dialog);
    auto *date = new QDateEdit(&dialog);
    auto *status = new QComboBox(&dialog);
    auto *x = new QDoubleSpinBox(&dialog);
    auto *y = new QDoubleSpinBox(&dialog);
    auto *actions = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, &dialog);

    client->setEditable(true);
    client->setInsertPolicy(QComboBox::NoInsert);
    client->lineEdit()->setPlaceholderText(QStringLiteral("Выберите клиента или введите имя"));
    for(const Client &contact : state.clients)
    {
        client->addItem(contact.name, QVariant::fromValue<qint64>(contact.id));
    }
    client->setCurrentIndex(job.client_id ? client->findData(QVariant::fromValue<qint64>(job.client_id)) : -1);
    if(client->currentIndex() < 0)
    {
        client->setEditText(job.client);
    }

    date->setCalendarPopup(true);
    date->setDisplayFormat(QStringLiteral("dd.MM.yyyy"));
    date->setDateRange(QDate(1, 1, 1), QDate(9999, 12, 31));
    date->setDate(job.date);
    add_status_options(*status);
    status->setCurrentIndex(status->findData(static_cast<int>(job.status)));
    for(QDoubleSpinBox *field : {x, y})
    {
        field->setRange(-max_job_coordinate_km, max_job_coordinate_km);
        field->setDecimals(6);
    }
    x->setValue(job.x);
    y->setValue(job.y);
    const double displayed_x = x->value();
    const double displayed_y = y->value();
    actions->button(QDialogButtonBox::Save)->setText(QStringLiteral("Сохранить"));
    actions->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("Отмена"));

    form->addRow(QStringLiteral("Клиент"), client);
    form->addRow(QStringLiteral("Адрес"), address);
    form->addRow(QStringLiteral("Дата выезда"), date);
    form->addRow(QStringLiteral("Статус"), status);
    form->addRow(QStringLiteral("X, км от базы"), x);
    form->addRow(QStringLiteral("Y, км от базы"), y);
    form->addRow(actions);

    QObject::connect(actions, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    QObject::connect(actions, &QDialogButtonBox::accepted, &dialog, [&]
    {
        Job edited = job;
        edited.client = client->currentText().trimmed();
        edited.client_id = edited.client == client->itemText(client->currentIndex())
            ? client->currentData().toLongLong() : 0;
        edited.address = address->text().trimmed();
        edited.date = date->date();
        edited.status = static_cast<Job_Status>(status->currentData().toInt());
        edited.x = x->value() == displayed_x ? job.x : x->value();
        edited.y = y->value() == displayed_y ? job.y : y->value();

        QString error;
        if(!save_job(*state.db, edited, error))
        {
            show_error(dialog, error);
            return;
        }

        job = std::move(edited);
        dialog.accept();
    });

    if(dialog.exec() == QDialog::Accepted)
    {
        const QSignalBlocker blocker(state.status_filter);
        state.status_filter->setCurrentIndex(0);
        reload_views(state, job.date);
        state.window.statusBar()->showMessage(QStringLiteral("Заявка сохранена"), 4000);
    }
}

void
open_job_by_id(Window_State &state, std::int64_t id)
{
    const auto job = std::ranges::find(state.jobs, id, &Job::id);
    if(job != state.jobs.end())
    {
        edit_job(state, *job);
    }
}

void
open_selected_job(Window_State &state)
{
    const QModelIndexList rows = state.table->selectionModel()->selectedRows();
    if(rows.size() == 1)
    {
        open_job_by_id(state, rows.front().data(job_id_role).toLongLong());
    }
}

QLabel *
add_label(QBoxLayout &layout, const QString &text, const QString &name)
{
    auto *label = new QLabel(text);
    label->setObjectName(name);
    layout.addWidget(label);

    return label;
}

void
queue_view_fit(QGraphicsView *view)
{
    if(view->isVisible())
    {
        QTimer::singleShot(0, view, [view]
        {
            view->fitInView(view->sceneRect(), Qt::KeepAspectRatio);
        });
    }
}

void
refit_visible_views(const Window_State &state)
{
    queue_view_fit(state.map);
    queue_view_fit(state.dashboard.activity_chart);
    queue_view_fit(state.dashboard.status_chart);
}

void
build_window(Window_State &state)
{
    auto *root = new QWidget(&state.window);
    auto *shell = new QHBoxLayout(root);
    shell->setContentsMargins(0, 0, 0, 0);
    shell->setSpacing(0);

    auto *sidebar = new QWidget(root);
    sidebar->setObjectName(QStringLiteral("navigation"));
    sidebar->setFixedWidth(168);
    auto *navigation = new QVBoxLayout(sidebar);
    navigation->setContentsMargins(14, 19, 14, 14);
    navigation->setSpacing(6);
    add_label(*navigation, QStringLiteral("Сервис CRM"), QStringLiteral("brand"));
    navigation->addSpacing(16);
    shell->addWidget(sidebar);

    auto *workspace = new QWidget(root);
    auto *layout = new QVBoxLayout(workspace);
    layout->setContentsMargins(20, 12, 20, 12);
    layout->setSpacing(11);
    shell->addWidget(workspace, 1);

    auto *toolbar = new QWidget(workspace);
    auto *toolbar_layout = new QHBoxLayout(toolbar);
    toolbar_layout->setContentsMargins(0, 1, 0, 5);
    auto *title = add_label(*toolbar_layout, QStringLiteral("Обзор"), QStringLiteral("appTitle"));
    toolbar_layout->addStretch();
    state.demo_button = new QPushButton(QStringLiteral("Демоданные"), toolbar);
    state.demo_button->setObjectName(QStringLiteral("primary"));
    toolbar_layout->addWidget(state.demo_button);

    auto *job_actions = new QWidget(toolbar);
    auto *job_actions_layout = new QHBoxLayout(job_actions);
    job_actions_layout->setContentsMargins(0, 0, 0, 0);
    auto *import_button = new QPushButton(QStringLiteral("Импорт CSV"), job_actions);
    auto *new_button = new QPushButton(QStringLiteral("Новая заявка"), job_actions);
    new_button->setObjectName(QStringLiteral("primary"));
    job_actions_layout->addWidget(import_button);
    job_actions_layout->addWidget(new_button);
    toolbar_layout->addWidget(job_actions);
    job_actions->hide();
    layout->addWidget(toolbar);

    auto *pages = new QStackedWidget(workspace);
    pages->setObjectName(QStringLiteral("crmPages"));
    state.dashboard = build_dashboard(pages);
    state.clients_page = build_clients_page(pages, *state.db, state.jobs, [&state]
    {
        reload_views(state, state.date_filter->currentData().toDate());
    }, [&state](std::int64_t id)
    {
        open_job_by_id(state, id);
    });
    auto *jobs_page = new QWidget(pages);
    jobs_page->setObjectName(QStringLiteral("jobsPage"));
    pages->addWidget(state.dashboard.widget);
    pages->addWidget(state.clients_page.widget);
    pages->addWidget(jobs_page);
    layout->addWidget(pages, 1);

    auto *content = new QHBoxLayout(jobs_page);
    content->setContentsMargins(0, 0, 0, 0);
    content->setSpacing(12);

    auto *jobs_panel = new QWidget(jobs_page);
    jobs_panel->setObjectName(QStringLiteral("panel"));
    auto *jobs_layout = new QVBoxLayout(jobs_panel);
    jobs_layout->setContentsMargins(14, 14, 14, 14);
    add_label(*jobs_layout, QStringLiteral("Заявки на выезд"), QStringLiteral("panelTitle"));
    auto *filters = new QHBoxLayout;
    state.date_filter = new QComboBox(jobs_panel);
    state.date_filter->setAccessibleName(QStringLiteral("Дата выезда"));
    state.status_filter = new QComboBox(jobs_panel);
    state.status_filter->setAccessibleName(QStringLiteral("Статус заявки"));
    state.status_filter->addItem(QStringLiteral("Все статусы"), -1);
    add_status_options(*state.status_filter);
    state.edit_button = new QPushButton(QStringLiteral("Открыть заявку"), jobs_panel);
    filters->addWidget(state.date_filter);
    filters->addWidget(state.status_filter);
    filters->addStretch();
    filters->addWidget(state.edit_button);
    jobs_layout->addLayout(filters);

    state.model = new QStandardItemModel(0, 4, jobs_panel);
    state.model->setHorizontalHeaderLabels({QStringLiteral("Дата"), QStringLiteral("Клиент"),
                                           QStringLiteral("Адрес"), QStringLiteral("Статус")});
    auto *sort_model = new QSortFilterProxyModel(jobs_panel);
    sort_model->setSourceModel(state.model);
    sort_model->setSortCaseSensitivity(Qt::CaseInsensitive);

    state.table = new QTableView(jobs_panel);
    state.table->setObjectName(QStringLiteral("jobsTable"));
    state.table->setModel(sort_model);
    state.table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    state.table->setSelectionBehavior(QAbstractItemView::SelectRows);
    state.table->setSelectionMode(QAbstractItemView::ExtendedSelection);
    state.table->setAlternatingRowColors(true);
    state.table->setShowGrid(false);
    state.table->verticalHeader()->hide();
    state.table->verticalHeader()->setDefaultSectionSize(34);
    state.table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
    state.table->setColumnWidth(0, 103);
    state.table->setColumnWidth(1, 137);
    state.table->setColumnWidth(3, 100);
    state.table->setSortingEnabled(true);
    state.table->sortByColumn(0, Qt::AscendingOrder);
    jobs_layout->addWidget(state.table, 1);
    state.job_count = add_label(*jobs_layout, {}, QStringLiteral("secondary"));
    content->addWidget(jobs_panel, 6);

    auto *map_panel = new QWidget(jobs_page);
    map_panel->setObjectName(QStringLiteral("panel"));
    auto *map_layout = new QVBoxLayout(map_panel);
    map_layout->setContentsMargins(14, 14, 14, 14);
    add_label(*map_layout, QStringLiteral("Маршрут мастера"), QStringLiteral("panelTitle"));
    state.route_hint = add_label(*map_layout, {}, QStringLiteral("secondary"));
    state.map = new QGraphicsView(map_panel);
    state.map->setAccessibleName(QStringLiteral("Схема маршрута"));
    state.map->setScene(new QGraphicsScene(state.map));
    state.map->setRenderHint(QPainter::Antialiasing);
    state.map->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    state.map->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    map_layout->addWidget(state.map, 1);
    auto *legend = new QHBoxLayout;
    add_label(*legend, QStringLiteral("┄ Исходный"), QStringLiteral("legend"))
        ->setToolTip(QStringLiteral("Порядок создания или импорта заявок"));
    add_label(*legend, QStringLiteral("━ Оптимизированный"), QStringLiteral("metrics"));
    legend->addStretch();
    add_label(*legend, QStringLiteral("По прямой"), QStringLiteral("secondary"));
    map_layout->addLayout(legend);
    state.route_metrics = add_label(*map_layout, {}, QStringLiteral("metrics"));
    state.route_metrics->setWordWrap(true);
    state.optimize_button = new QPushButton(QStringLiteral("Рассчитать маршрут"), map_panel);
    state.optimize_button->setObjectName(QStringLiteral("primary"));
    state.optimize_button->setToolTip(QStringLiteral("Расчёт по выделенным или всем заявкам за выбранный день"));
    map_layout->addWidget(state.optimize_button);
    content->addWidget(map_panel, 5);

    auto *navigation_group = new QButtonGroup(sidebar);
    struct Navigation_Item
    {
        const char16_t *label;
        const char16_t *title;
        QWidget *page;
    };
    const Navigation_Item navigation_items[] = {
        {u"Обзор", u"Обзор", state.dashboard.widget},
        {u"Клиенты", u"Клиенты", state.clients_page.widget},
        {u"Заявки", u"Заявки и маршруты", jobs_page},
    };
    for(const auto &item : navigation_items)
    {
        auto *button = new QPushButton(QString::fromUtf16(item.label), sidebar);
        button->setObjectName(QStringLiteral("navigationButton"));
        button->setCheckable(true);
        navigation_group->addButton(button);
        button->setChecked(item.page == pages->currentWidget());
        navigation->addWidget(button);
        QObject::connect(button, &QPushButton::clicked, pages, [pages, title, jobs_page, job_actions, &state, item]
        {
            pages->setCurrentWidget(item.page);
            title->setText(QString::fromUtf16(item.title));
            job_actions->setVisible(item.page == jobs_page);
            refit_visible_views(state);
        });
    }
    navigation->addStretch();

    QObject::connect(state.demo_button, &QPushButton::clicked, &state.window, [&state]
    {
        read_import(state, QStringLiteral(":/data/demo.csv"), QDate(2026, 11, 27), true);
    });
    QObject::connect(import_button, &QPushButton::clicked, &state.window, [&state]
    {
        const QString file = QFileDialog::getOpenFileName(&state.window, QStringLiteral("Импорт заявок"),
                                                         {}, QStringLiteral("Таблицы CSV (*.csv)"));
        read_import(state, file, {});
    });
    QObject::connect(new_button, &QPushButton::clicked, &state.window, [&state]
    {
        QDate date = state.date_filter->currentData().toDate();
        if(!date.isValid())
        {
            date = QDate::currentDate();
        }

        edit_job(state, {0, {}, {}, date, Job_Status::pending, 0.0, 0.0});
    });
    QObject::connect(state.edit_button, &QPushButton::clicked, &state.window, [&state]
    {
        open_selected_job(state);
    });
    QObject::connect(state.table, &QTableView::doubleClicked, &state.window, [&state]
    {
        open_selected_job(state);
    });
    QObject::connect(state.date_filter, &QComboBox::currentIndexChanged, &state.window, [&state]
    {
        refresh_table(state);
    });
    QObject::connect(state.status_filter, &QComboBox::currentIndexChanged, &state.window, [&state]
    {
        refresh_table(state);
    });
    QObject::connect(state.table->selectionModel(), &QItemSelectionModel::selectionChanged, &state.window, [&state]
    {
        refresh_visits(state);
    });
    QObject::connect(state.optimize_button, &QPushButton::clicked, &state.window, [&state]
    {
        state.calculating = true;
        state.result_current = true;
        state.watcher.setFuture(QtConcurrent::run([visits = state.visits]
        {
            return optimize_route(visits, depot);
        }));
        render_route(state);
    });
    QObject::connect(&state.watcher, &QFutureWatcher<Route_Result>::finished, &state.window, [&state]
    {
        state.calculating = false;
        if(state.result_current)
        {
            state.route = state.watcher.result();
        }
        render_route(state);
    });

    state.window.setWindowTitle(QStringLiteral("Сервис CRM"));
    state.window.setCentralWidget(root);
    state.window.setMinimumSize(1100, 640);
    state.window.resize(1300, 740);
    state.window.setStyleSheet(window_style);
    state.window.statusBar()->setSizeGripEnabled(false);
}
}

int
run_window(QSqlDatabase &db)
{
    Window_State state;
    state.db = &db;
    build_window(state);
    state.window.show();
    reload_views(state, QDate::currentDate());

    const auto refit_window = [&state]
    {
        refit_visible_views(state);
    };
    QObject::connect(state.window.windowHandle(), &QWindow::widthChanged, state.map, refit_window);
    QObject::connect(state.window.windowHandle(), &QWindow::heightChanged, state.map, refit_window);
    refit_window();

    return QApplication::exec();
}
}
