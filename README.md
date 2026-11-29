# FieldDispatch CRM

An offline desktop CRM for field service, built with C++20, Qt 6 Widgets, and SQLite. It manages client records, notes, and service requests, shows activity on a dashboard, and optimizes visit routes.

## Architecture

![UML component diagram of the FieldDispatch executable and its local SQLite database](docs/architecture.svg)

FieldDispatch runs as a single desktop process. The main window coordinates the dashboard, client records, and jobs. After a job is saved, it reloads the data so the dashboard and the client's history reflect the same records.

The storage module handles SQLite migrations, SQL queries, and transactional CSV imports. Jobs and notes link to clients by ID. The routing library takes visit coordinates and returns the visit order and route lengths. Qt Concurrent runs the calculation in a worker thread and the interface displays the result. [PlantUML source](docs/architecture.puml)

## Static build

Use a release build of the static Qt 6 SDK with the same compiler and target architecture as FieldDispatch. Point `CMAKE_PREFIX_PATH` to the SDK's install prefix. To build the SDK, download and unpack the `qtbase-everywhere-src` archive for your Qt version. The examples below use Qt 6.8.3 and CMake 3.25 or later. [Qt Base source archive](https://download.qt.io/archive/qt/6.8/6.8.3/submodules/)

### Windows with MSVC

Use an up-to-date Visual Studio 2022 installation with the Desktop development with C++ workload and a Windows SDK. Start PowerShell from the **x64 Native Tools Command Prompt for VS 2022** with CMake, Ninja, and Python 3 on `PATH`. Use short paths for the Qt sources and installation. [Qt for Windows build requirements](https://doc.qt.io/qt-6.8/windows-building.html)

From the repository root, build and install Qt Base with the static MSVC runtime and bundled SQLite.

```powershell
$qtSource = 'C:/src/qtbase-everywhere-src-6.8.3'
$qtPrefix = 'C:/Qt/6.8.3-static-msvc'

New-Item -ItemType Directory -Force build/qtbase-msvc | Out-Null
Push-Location build/qtbase-msvc
& "$qtSource/configure.bat" -prefix $qtPrefix -release -static -static-runtime `
    -opensource -c++std c++20 -nomake examples -nomake tests -sql-sqlite -sqlite qt
cmake --build . --parallel
cmake --install .
Pop-Location
```

Build and test FieldDispatch from the repository root.

```powershell
cmake --preset windows-msvc "-DCMAKE_PREFIX_PATH=$qtPrefix"
cmake --build --preset windows-msvc
ctest --preset windows-msvc
```

The executable is `build/windows-msvc/Release/field_dispatch.exe`.

### Linux with Clang

Install Clang, the system C/C++ development toolchain, CMake, Ninja, Python 3, and the development libraries for the XCB platform plugin. FieldDispatch uses an X11 or XWayland session. Linux system libraries such as the C runtime and X11/XCB are supplied by the distribution. [Qt for X11 build requirements](https://doc.qt.io/qt-6.8/linux-requirements.html)

From the repository root, build and install Qt Base with Clang and bundled SQLite.

```bash
qt_source=/path/to/qtbase-everywhere-src-6.8.3
qt_prefix="$HOME/.local/qt/6.8.3-static-clang"

mkdir -p build/qtbase-clang
(
    cd build/qtbase-clang
    CC=clang CXX=clang++ "$qt_source/configure" -platform linux-clang \
        -prefix "$qt_prefix" -release -static -opensource \
        -nomake examples -nomake tests -xcb -sql-sqlite -sqlite qt
    cmake --build . --parallel
    cmake --install .
)
```

Build and test FieldDispatch from the repository root.

```bash
cmake --preset linux-clang "-DCMAKE_PREFIX_PATH=$qt_prefix"
cmake --build --preset linux-clang
ctest --preset linux-clang
```

The executable is `build/linux-clang/field_dispatch`.

## Demo

1. In an empty database, select **Демоданные** to load 27 service requests and 15 clients.
2. Open **Клиенты**, pick a client, and switch between notes under **Заметки** and job history under **Заявки**. Double-click a job to open it.
3. Open the main **Заявки** view, choose November 27, 2026, and select **Рассчитать маршрут**. The solid line shows the optimized route and the dashed line shows the original order.

The demo reduces the straight-line distance for 12 visits from 184.65 km to 64.07 km, including the return to base. The routing library builds a nearest-neighbor route and refines it with 2-opt.

## CSV import

Use UTF-8 with the header `client,address,date,status,x,y`. Dates use `YYYY-MM-DD` and statuses are `pending`, `in_progress`, or `done`. Coordinates are kilometers from the base and use a dot as the decimal separator. An import error rolls back the entire batch. [Example CSV](data/demo.csv)
