#include "clients_page.h"

#include "job_status_label.h"
#include "storage.h"

#include <QAbstractItemView>
#include <QDateTime>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHeaderView>
#include <QHBoxLayout>
#include <QItemSelectionModel>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QLocale>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSortFilterProxyModel>
#include <QStandardItemModel>
#include <QTabWidget>
#include <QTableView>
#include <QVBoxLayout>

#include <algorithm>
#include <utility>

namespace dispatch
{
namespace
{
constexpr int record_id_role = Qt::UserRole + 1;
constexpr int note_text_role = Qt::UserRole + 2;
constexpr int note_date_role = Qt::UserRole + 3;

struct Client_Details
{
    QWidget *widget = nullptr;
    QLabel *name = nullptr;
    QLabel *phone = nullptr;
    QLabel *email = nullptr;
    QLabel *notes_status = nullptr;
    QPushButton *edit_client = nullptr;
    QPushButton *new_note = nullptr;
    QPushButton *edit_note = nullptr;
    QListWidget *history = nullptr;
    QPlainTextEdit *preview = nullptr;
    QTableView *jobs_table = nullptr;
    QStandardItemModel *jobs_model = nullptr;
    QLabel *jobs_status = nullptr;
    QPushButton *open_job = nullptr;
};

QLabel *
add_label(QBoxLayout &layout, const QString &text, const QString &name)
{
    auto *label = new QLabel(text);
    label->setObjectName(name);
    label->setTextFormat(Qt::PlainText);
    layout.addWidget(label);

    return label;
}

void
set_dialog_labels(QDialogButtonBox &buttons, const QString &save_name)
{
    QPushButton *save = buttons.button(QDialogButtonBox::Save);
    save->setText(QStringLiteral("Сохранить"));
    save->setObjectName(save_name);
    buttons.button(QDialogButtonBox::Cancel)->setText(QStringLiteral("Отмена"));
}

Client
selected_client(const QTableView &table)
{
    const QModelIndex first = table.currentIndex().siblingAtColumn(0);
    if(!first.isValid())
    {
        return {};
    }

    return {
        first.data(record_id_role).toLongLong(), first.data().toString(),
        first.siblingAtColumn(1).data().toString(), first.siblingAtColumn(2).data().toString(),
    };
}

bool
select_client(QTableView &table, std::int64_t id)
{
    for(int row = 0;
        row < table.model()->rowCount();
        ++row)
    {
        const QModelIndex index = table.model()->index(row, 0);
        if(index.data(record_id_role).toLongLong() == id)
        {
            table.selectionModel()->setCurrentIndex(index, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
            table.scrollTo(index);
            return true;
        }
    }

    return false;
}

void
select_first_client(QTableView &table)
{
    if(table.model()->rowCount() > 0 && !table.currentIndex().isValid())
    {
        table.selectionModel()->setCurrentIndex(table.model()->index(0, 0),
                                                QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
    }
}

void
update_summary(const Clients_Page &page)
{
    page.summary->setText(QStringLiteral("Контактов в списке: %1").arg(page.table->model()->rowCount()));
}

void
show_notes(const Client_Details &details, const Client &client, QSqlDatabase &db, std::int64_t selected_id = 0)
{
    details.history->clear();
    details.preview->clear();
    details.edit_note->setEnabled(false);
    details.notes_status->show();

    const bool has_client = client.id != 0;
    details.name->setText(has_client ? client.name : QStringLiteral("Карточка клиента"));
    details.phone->setText(client.phone.isEmpty() ? QStringLiteral("—") : client.phone);
    details.email->setText(client.email.isEmpty() ? QStringLiteral("—") : client.email);
    details.edit_client->setEnabled(has_client);
    details.new_note->setEnabled(has_client);
    if(!has_client)
    {
        details.notes_status->setText(QStringLiteral("Выберите клиента или создайте новый контакт."));
        return;
    }

    QString error;
    const auto notes = load_client_notes(db, client.id, error);
    if(!error.isEmpty())
    {
        details.notes_status->setText(error);
        return;
    }
    details.notes_status->setText(notes.empty() ? QStringLiteral("У клиента пока нет заметок.") : QString{});
    details.notes_status->setVisible(notes.empty());

    QListWidgetItem *selected = nullptr;
    const QLocale locale;
    for(const Client_Note &note : notes)
    {
        const QString date = locale.toString(note.created_at.toLocalTime(), QStringLiteral("dd MMM yyyy · HH:mm"));
        QString summary = note.text.simplified();
        if(summary.size() > 78)
        {
            summary = summary.left(75) + QStringLiteral("…");
        }

        auto *item = new QListWidgetItem(date + QLatin1Char('\n') + summary, details.history);
        item->setData(record_id_role, QVariant::fromValue<qlonglong>(note.id));
        item->setData(note_text_role, note.text);
        item->setData(note_date_role, note.created_at);
        item->setSizeHint(QSize(0, 58));
        if(note.id == selected_id)
        {
            selected = item;
        }
    }

    details.history->setCurrentItem(selected ? selected : details.history->item(0));
}

void
show_job_history(const Client_Details &details, std::int64_t client_id, std::span<const Job> jobs)
{
    details.open_job->setEnabled(false);
    const int previous_count = details.jobs_model->rowCount();
    if(previous_count > 0)
    {
        details.jobs_model->removeRows(0, previous_count);
    }

    if(client_id == 0)
    {
        details.jobs_status->setText(QStringLiteral("Выберите клиента, чтобы увидеть его заявки."));
        return;
    }

    std::vector<const Job *> history;
    for(const Job &job : jobs)
    {
        if(job.client_id == client_id)
        {
            history.push_back(&job);
        }
    }
    if(history.empty())
    {
        details.jobs_status->setText(QStringLiteral("У клиента пока нет заявок."));
        return;
    }

    std::ranges::sort(history, std::ranges::greater{}, [](const Job *job)
    {
        return std::pair(job->date, job->id);
    });
    const QLocale locale;
    for(const Job *job : history)
    {
        auto *date = new QStandardItem(locale.toString(job->date, QStringLiteral("dd.MM.yyyy")));
        date->setData(QVariant::fromValue<qlonglong>(job->id), record_id_role);
        auto *address = new QStandardItem(job->address);
        address->setToolTip(job->address);
        details.jobs_model->appendRow({date, address, new QStandardItem(job_status_label(job->status))});
    }

    details.jobs_status->setText(QStringLiteral("Заявок: %1").arg(details.jobs_model->rowCount()));
}

bool
edit_contact(QWidget *parent, QSqlDatabase &db, Client &client)
{
    QDialog dialog(parent);
    dialog.setWindowTitle(client.id ? QStringLiteral("Изменить клиента") : QStringLiteral("Новый клиент"));
    dialog.setMinimumWidth(420);
    auto *form = new QFormLayout(&dialog);
    auto *name = new QLineEdit(client.name);
    name->setObjectName(QStringLiteral("clientNameInput"));
    auto *phone = new QLineEdit(client.phone);
    phone->setObjectName(QStringLiteral("clientPhoneInput"));
    auto *email = new QLineEdit(client.email);
    email->setObjectName(QStringLiteral("clientEmailInput"));
    auto *error_label = new QLabel;
    error_label->setObjectName(QStringLiteral("clientEditorError"));
    error_label->setTextFormat(Qt::PlainText);
    error_label->setWordWrap(true);
    error_label->setStyleSheet(QStringLiteral("color: #f3aa95"));
    error_label->hide();
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
    set_dialog_labels(*buttons, QStringLiteral("clientSaveButton"));
    form->addRow(QStringLiteral("Имя или компания"), name);
    form->addRow(QStringLiteral("Телефон"), phone);
    form->addRow(QStringLiteral("Эл. почта"), email);
    form->addRow(error_label);
    form->addRow(buttons);
    name->setFocus();

    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, [&]
    {
        Client updated{client.id, name->text().trimmed(), phone->text().trimmed(), email->text().trimmed()};
        QString error;
        if(!save_client(db, updated, error))
        {
            error_label->setText(error);
            error_label->show();
            return;
        }

        client = updated;
        dialog.accept();
    });

    return dialog.exec() == QDialog::Accepted;
}

void
open_contact_editor(const Clients_Page &page,
                    QLineEdit &search,
                    QSqlDatabase &db,
                    Client client,
                    const std::function<void()> &changed)
{
    if(edit_contact(page.widget, db, client))
    {
        changed();
        if(!select_client(*page.table, client.id))
        {
            search.clear();
            select_client(*page.table, client.id);
        }
    }
}

bool
edit_note(QWidget *parent, QSqlDatabase &db, Client_Note &note)
{
    QDialog dialog(parent);
    dialog.setWindowTitle(note.id ? QStringLiteral("Изменить заметку") : QStringLiteral("Новая заметка"));
    dialog.setMinimumSize(460, 280);
    auto *layout = new QVBoxLayout(&dialog);
    auto *editor = new QPlainTextEdit;
    editor->setObjectName(QStringLiteral("noteTextInput"));
    editor->setAccessibleName(QStringLiteral("Текст заметки"));
    editor->setPlaceholderText(QStringLiteral("Напишите заметку о клиенте…"));
    editor->setPlainText(note.text);
    layout->addWidget(editor);
    auto *error_label = add_label(*layout, {}, QStringLiteral("noteEditorError"));
    error_label->setWordWrap(true);
    error_label->setStyleSheet(QStringLiteral("color: #f3aa95"));
    error_label->hide();
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
    set_dialog_labels(*buttons, QStringLiteral("noteSaveButton"));
    layout->addWidget(buttons);
    editor->setFocus();

    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, [&]
    {
        Client_Note updated{note.id, note.client_id, editor->toPlainText().trimmed(), note.created_at};
        QString error;
        if(!save_client_note(db, updated, error))
        {
            error_label->setText(error);
            error_label->show();
            return;
        }

        note = updated;
        dialog.accept();
    });

    return dialog.exec() == QDialog::Accepted;
}

void
open_note_editor(const Client_Details &details, const Client &client, QSqlDatabase &db, const QListWidgetItem *item)
{
    if(client.id == 0)
    {
        return;
    }

    Client_Note note;
    note.client_id = client.id;
    if(item)
    {
        note.id = item->data(record_id_role).toLongLong();
        note.text = item->data(note_text_role).toString();
        note.created_at = item->data(note_date_role).toDateTime();
    }
    else
    {
        note.created_at = QDateTime::currentDateTimeUtc();
    }

    if(edit_note(details.widget, db, note))
    {
        show_notes(details, client, db, note.id);
    }
}

Client_Details
build_details()
{
    Client_Details details;
    details.widget = new QWidget;
    details.widget->setObjectName(QStringLiteral("clientDetailPanel"));
    auto *layout = new QVBoxLayout(details.widget);
    layout->setContentsMargins(18, 18, 18, 18);
    layout->setSpacing(12);

    auto *contact_header = new QHBoxLayout;
    details.name = add_label(*contact_header, QStringLiteral("Карточка клиента"), QStringLiteral("clientDisplayName"));
    details.name->setWordWrap(true);
    contact_header->setStretch(0, 1);
    details.edit_client = new QPushButton(QStringLiteral("Изменить клиента"));
    details.edit_client->setObjectName(QStringLiteral("clientEditButton"));
    details.edit_client->setEnabled(false);
    contact_header->addWidget(details.edit_client);
    layout->addLayout(contact_header);

    auto *contact = new QHBoxLayout;
    auto *phone = new QVBoxLayout;
    add_label(*phone, QStringLiteral("Телефон"), QStringLiteral("secondary"));
    details.phone = add_label(*phone, QStringLiteral("—"), QStringLiteral("clientPhoneValue"));
    details.phone->setTextInteractionFlags(Qt::TextSelectableByMouse);
    auto *email = new QVBoxLayout;
    add_label(*email, QStringLiteral("Эл. почта"), QStringLiteral("secondary"));
    details.email = add_label(*email, QStringLiteral("—"), QStringLiteral("clientEmailValue"));
    details.email->setWordWrap(true);
    details.email->setTextInteractionFlags(Qt::TextSelectableByMouse);
    contact->addLayout(phone, 2);
    contact->addLayout(email, 3);
    layout->addLayout(contact);
    layout->addSpacing(12);

    auto *tabs = new QTabWidget(details.widget);
    tabs->setObjectName(QStringLiteral("clientDetailsTabs"));
    layout->addWidget(tabs, 1);

    auto *notes_tab = new QWidget(tabs);
    notes_tab->setObjectName(QStringLiteral("clientNotesTab"));
    auto *notes_layout = new QVBoxLayout(notes_tab);
    notes_layout->setContentsMargins(0, 10, 0, 0);
    notes_layout->setSpacing(8);
    tabs->addTab(notes_tab, QStringLiteral("Заметки"));

    auto *notes_header = new QHBoxLayout;
    notes_header->addStretch();
    details.edit_note = new QPushButton(QStringLiteral("Изменить заметку"));
    details.edit_note->setObjectName(QStringLiteral("noteEditButton"));
    details.edit_note->setEnabled(false);
    details.new_note = new QPushButton(QStringLiteral("Новая заметка"));
    details.new_note->setObjectName(QStringLiteral("noteNewButton"));
    details.new_note->setEnabled(false);
    notes_header->addWidget(details.edit_note);
    notes_header->addWidget(details.new_note);
    notes_layout->addLayout(notes_header);

    details.notes_status = add_label(*notes_layout, QStringLiteral("Выберите клиента или создайте новый контакт."),
                                    QStringLiteral("secondary"));
    details.notes_status->setWordWrap(true);
    auto *note_content = new QHBoxLayout;
    details.history = new QListWidget;
    details.history->setObjectName(QStringLiteral("noteList"));
    details.history->setAccessibleName(QStringLiteral("История заметок"));
    details.history->setWordWrap(true);
    details.history->setTextElideMode(Qt::ElideRight);
    details.history->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    details.preview = new QPlainTextEdit;
    details.preview->setObjectName(QStringLiteral("notePreview"));
    details.preview->setAccessibleName(QStringLiteral("Текст выбранной заметки"));
    details.preview->setReadOnly(true);
    details.preview->setPlaceholderText(QStringLiteral("Текст заметки"));
    note_content->addWidget(details.history, 4);
    note_content->addWidget(details.preview, 5);
    notes_layout->addLayout(note_content, 1);

    auto *jobs_tab = new QWidget(tabs);
    jobs_tab->setObjectName(QStringLiteral("clientJobsTab"));
    auto *jobs_layout = new QVBoxLayout(jobs_tab);
    jobs_layout->setContentsMargins(0, 10, 0, 0);
    jobs_layout->setSpacing(8);
    tabs->addTab(jobs_tab, QStringLiteral("Заявки"));

    auto *jobs_header = new QHBoxLayout;
    details.jobs_status = add_label(*jobs_header, QStringLiteral("Выберите клиента, чтобы увидеть его заявки."),
                                    QStringLiteral("clientJobsStatus"));
    details.jobs_status->setWordWrap(true);
    jobs_header->setStretch(0, 1);
    details.open_job = new QPushButton(QStringLiteral("Открыть заявку"), jobs_tab);
    details.open_job->setObjectName(QStringLiteral("clientJobOpenButton"));
    details.open_job->setEnabled(false);
    jobs_header->addWidget(details.open_job);
    jobs_layout->addLayout(jobs_header);

    auto *jobs_table = new QTableView(jobs_tab);
    details.jobs_table = jobs_table;
    jobs_table->setObjectName(QStringLiteral("clientJobsTable"));
    jobs_table->setAccessibleName(QStringLiteral("История заявок клиента"));
    details.jobs_model = new QStandardItemModel(0, 3, jobs_table);
    details.jobs_model->setHorizontalHeaderLabels({QStringLiteral("Дата выезда"), QStringLiteral("Адрес"),
                                                   QStringLiteral("Статус")});
    jobs_table->setModel(details.jobs_model);
    jobs_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    jobs_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    jobs_table->setSelectionMode(QAbstractItemView::SingleSelection);
    jobs_table->setAlternatingRowColors(true);
    jobs_table->setWordWrap(false);
    jobs_table->setShowGrid(false);
    jobs_table->verticalHeader()->hide();
    jobs_table->verticalHeader()->setDefaultSectionSize(36);
    jobs_table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    jobs_table->setColumnWidth(0, 112);
    jobs_table->setColumnWidth(2, 110);
    jobs_layout->addWidget(jobs_table, 1);

    return details;
}
}

Clients_Page
build_clients_page(QWidget *parent, QSqlDatabase &db,
                   const std::vector<Job> &jobs, std::function<void()> changed,
                   std::function<void(std::int64_t)> open_job)
{
    Clients_Page page;
    page.widget = new QWidget(parent);
    page.widget->setObjectName(QStringLiteral("clientsPage"));
    page.widget->setStyleSheet(QStringLiteral(R"(
        QWidget#clientDirectoryPanel, QWidget#clientDetailPanel {
            background: #1b2831; border: 1px solid #34454f; border-radius: 9px;
        }
        QWidget#clientDirectoryPanel QLabel, QWidget#clientDetailPanel QLabel { background: transparent; }
        QWidget#clientNotesTab, QWidget#clientJobsTab { background: #1b2831; }
        QLabel#clientPanelTitle { font-size: 17px; font-weight: 650; }
        QLabel#clientDisplayName { font-size: 23px; font-weight: 650; }
        QLabel#clientJobsStatus { color: #aebfc8; }
        QTabWidget#clientDetailsTabs::pane { border: 0; border-top: 1px solid #34454f; }
        QTabBar::tab {
            background: #1b2831; color: #aebfc8; padding: 7px 14px;
            border: 0; border-bottom: 2px solid transparent;
        }
        QTabBar::tab:hover { background: #24343f; }
        QTabBar::tab:selected { color: #a8f0e1; border-bottom-color: #79e0cc; font-weight: 650; }
        QListWidget, QPlainTextEdit {
            background: #17232b; border: 1px solid #34454f; border-radius: 5px;
            selection-background-color: #315a5d; selection-color: #f3fffd;
        }
        QListWidget::item { padding: 4px 8px; border-bottom: 1px solid #293b46; }
        QPlainTextEdit { padding: 6px; }
        QPushButton#clientNewButton:enabled, QPushButton#noteNewButton:enabled {
            background: #79e0cc; color: #112a28; font-weight: 650;
        }
        QPushButton#clientNewButton:hover, QPushButton#noteNewButton:hover { background: #9bf0df; }
    )"));
    auto *layout = new QHBoxLayout(page.widget);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(14);

    auto *directory = new QWidget;
    directory->setObjectName(QStringLiteral("clientDirectoryPanel"));
    directory->setMinimumWidth(320);
    auto *directory_layout = new QVBoxLayout(directory);
    directory_layout->setContentsMargins(16, 16, 16, 16);
    directory_layout->setSpacing(12);
    auto *header = new QHBoxLayout;
    add_label(*header, QStringLiteral("Контакты"), QStringLiteral("clientPanelTitle"));
    header->addStretch();
    auto *new_client = new QPushButton(QStringLiteral("Новый клиент"));
    new_client->setObjectName(QStringLiteral("clientNewButton"));
    header->addWidget(new_client);
    directory_layout->addLayout(header);

    auto *search = new QLineEdit;
    search->setObjectName(QStringLiteral("clientSearch"));
    search->setAccessibleName(QStringLiteral("Поиск контактов"));
    search->setPlaceholderText(QStringLiteral("Имя, телефон или почта"));
    search->setClearButtonEnabled(true);
    directory_layout->addWidget(search);

    page.model = new QStandardItemModel(0, 3, directory);
    page.model->setHorizontalHeaderLabels({QStringLiteral("Клиент"), QStringLiteral("Телефон"), QStringLiteral("Эл. почта")});
    auto *filter = new QSortFilterProxyModel(directory);
    filter->setSourceModel(page.model);
    filter->setFilterKeyColumn(-1);
    filter->setFilterCaseSensitivity(Qt::CaseInsensitive);
    filter->sort(0);

    page.table = new QTableView;
    page.table->setObjectName(QStringLiteral("clientTable"));
    page.table->setAccessibleName(QStringLiteral("Контакты"));
    page.table->setModel(filter);
    page.table->setSelectionBehavior(QAbstractItemView::SelectRows);
    page.table->setSelectionMode(QAbstractItemView::SingleSelection);
    page.table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    page.table->setAlternatingRowColors(true);
    page.table->setShowGrid(false);
    page.table->hideColumn(2);
    page.table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    page.table->setColumnWidth(1, 145);
    page.table->verticalHeader()->hide();
    page.table->verticalHeader()->setDefaultSectionSize(38);
    directory_layout->addWidget(page.table, 1);
    page.summary = add_label(*directory_layout, {}, QStringLiteral("secondary"));
    update_summary(page);
    layout->addWidget(directory, 2);

    const Client_Details details = build_details();
    layout->addWidget(details.widget, 3);
    QObject::connect(page.table->selectionModel(), &QItemSelectionModel::currentRowChanged, page.widget,
                     [details, table = page.table, &db, &jobs]
    {
        const Client client = selected_client(*table);
        show_notes(details, client, db);
        show_job_history(details, client.id, jobs);
    });
    const auto open_history_job = [open_job = std::move(open_job)](const QModelIndex &index)
    {
        const auto id = index.siblingAtColumn(0).data(record_id_role).toLongLong();
        if(id)
        {
            open_job(id);
        }
    };
    QObject::connect(details.jobs_table->selectionModel(), &QItemSelectionModel::currentRowChanged, page.widget,
                     [button = details.open_job](const QModelIndex &current)
    {
        button->setEnabled(current.isValid());
    });
    QObject::connect(details.open_job, &QPushButton::clicked, page.widget,
                     [table = details.jobs_table, open_history_job]
    {
        open_history_job(table->currentIndex());
    });
    QObject::connect(details.jobs_table, &QTableView::doubleClicked, page.widget, open_history_job);
    QObject::connect(details.history, &QListWidget::currentItemChanged, page.widget, [details](const QListWidgetItem *item)
    {
        details.preview->setPlainText(item ? item->data(note_text_role).toString() : QString{});
        details.edit_note->setEnabled(item != nullptr);
    });
    QObject::connect(search, &QLineEdit::textChanged, page.widget, [filter, page](const QString &text)
    {
        filter->setFilterFixedString(text.trimmed());
        select_first_client(*page.table);
        update_summary(page);
    });
    QObject::connect(new_client, &QPushButton::clicked, page.widget, [page, search, &db, changed]
    {
        open_contact_editor(page, *search, db, {}, changed);
    });
    QObject::connect(details.edit_client, &QPushButton::clicked, page.widget, [page, search, &db, changed]
    {
        Client client = selected_client(*page.table);
        if(client.id)
        {
            open_contact_editor(page, *search, db, client, changed);
        }
    });
    QObject::connect(details.new_note, &QPushButton::clicked, page.widget, [details, table = page.table, &db]
    {
        open_note_editor(details, selected_client(*table), db, nullptr);
    });
    QObject::connect(details.edit_note, &QPushButton::clicked, page.widget, [details, table = page.table, &db]
    {
        if(const QListWidgetItem *note = details.history->currentItem())
        {
            open_note_editor(details, selected_client(*table), db, note);
        }
    });

    return page;
}

void
reload_clients_page(Clients_Page &page, std::span<const Client> clients)
{
    const auto previous = selected_client(*page.table).id;
    page.table->selectionModel()->clear();
    const int old_count = page.model->rowCount();
    if(old_count > 0)
    {
        page.model->removeRows(0, old_count);
    }
    for(const Client &client : clients)
    {
        auto *name = new QStandardItem(client.name);
        name->setData(QVariant::fromValue<qlonglong>(client.id), record_id_role);
        page.model->appendRow({name, new QStandardItem(client.phone), new QStandardItem(client.email)});
    }

    if(!select_client(*page.table, previous))
    {
        select_first_client(*page.table);
    }
    update_summary(page);
}
}
