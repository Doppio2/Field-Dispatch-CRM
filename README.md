# FieldDispatch CRM

An offline desktop CRM for field service, built with C++20, Qt 6 Widgets, and SQLite. It manages client records, notes, and service requests, shows activity on a dashboard, and optimizes visit routes.

## Architecture

![UML component diagram of the FieldDispatch executable and its local SQLite database](docs/architecture.svg)

FieldDispatch runs as a single desktop process. The main window coordinates the dashboard, client records, and jobs. After a job is saved, it reloads the data so the dashboard and the client's history reflect the same records.

The storage module handles SQLite migrations, SQL queries, and transactional CSV imports. Jobs and notes link to clients by ID. The routing library takes visit coordinates and returns the visit order and route lengths. Qt Concurrent runs the calculation in a worker thread and the interface displays the result. [PlantUML source](docs/architecture.puml)

## Static build

On the first run, the scripts download Qt Base 6.8.3 and build it statically with CMake and Ninja. Later runs reuse the SDK from `.tools`. Each script builds FieldDispatch, runs CTest, and prints the executable path. [Qt Base source](https://github.com/qt/qtbase/tree/v6.8.3)

### Windows with MSVC

Install the **Desktop development with C++** workload in Visual Studio or Build Tools, including a Windows SDK and Ninja. Make CMake 3.21 or later and Git available on `PATH`. From the repository root, run the following command in PowerShell.

```powershell
.\build.bat
```

### Linux with Clang

Install Clang, the system C/C++ development tools, CMake 3.21 or later, Ninja, Git, `pkg-config`, and the XCB development libraries. Run the following command from the repository root. FieldDispatch uses an X11 or XWayland session and links the platform libraries supplied by the distribution. [Qt for X11 build requirements](https://doc.qt.io/qt-6.8/linux-requirements.html)

```sh
sh ./build.sh
```

## Demo

1. In an empty database, select **Демоданные** to load 27 service requests and 15 clients.
2. Open **Клиенты**, pick a client, and switch between notes under **Заметки** and job history under **Заявки**. Double-click a job to open it.
3. Open the main **Заявки** view, choose November 27, 2026, and select **Рассчитать маршрут**. The solid line shows the optimized route and the dashed line shows the original order.

The demo reduces the straight-line distance for 12 visits from 184.65 km to 64.07 km, including the return to base. The routing library builds a nearest-neighbor route and refines it with 2-opt.

## CSV import

Use UTF-8 with the header `client,address,date,status,x,y`. Dates use `YYYY-MM-DD` and statuses are `pending`, `in_progress`, or `done`. Coordinates are kilometers from the base and use a dot as the decimal separator. An import error rolls back the entire batch. [Example CSV](data/demo.csv)
