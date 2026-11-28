# Сервис CRM

Офлайн-CRM для выездного сервиса на C++20 и Qt 6 Widgets. Главная показывает статистику заявок по дням и статусам. В карточке клиента можно хранить телефон, email и заметки и просматривать историю его заявок. В разделе заявок можно планировать выезды и рассчитывать маршрут одного мастера. SQLite хранит данные между запусками.

## Запуск готовой версии

Открой `out/FieldDispatch.exe` двойным щелчком в Проводнике. Это сборка для Windows x64 со встроенными Qt, плагином Windows, SQLite и библиотеками GCC. Для запуска достаточно самого файла и штатных библиотек Windows.

## Статическая сборка на Windows

Проверено со статическим Qt 6.12.0 из MSYS2 и компилятором UCRT64. В командах `$qtSdk` указывает на распакованный локальный SDK. Для SDK, установленного через MSYS2, подставь `C:/msys64/ucrt64/qt6-static`. [Статический пакет Qt для MSYS2 UCRT64](https://packages.msys2.org/package/mingw-w64-ucrt-x86_64-qt6-static)

```powershell
$compilerRoot = 'C:/msys64/ucrt64'
$qtSdk = (Resolve-Path '.tools/qt-msys-ucrt64-6.12.0-2/ucrt64/qt6-static').Path
$make = 'C:/msys64/mingw64/bin/mingw32-make.exe'
$env:Path = "$compilerRoot/bin;$env:Path"

cmake -S . -B build/standalone -G 'MinGW Makefiles' "-DQt6_DIR=$qtSdk/lib/cmake/Qt6" "-DCMAKE_PREFIX_PATH=$qtSdk;$compilerRoot" "-DCMAKE_MAKE_PROGRAM=$make" "-DCMAKE_CXX_COMPILER=$compilerRoot/bin/g++.exe" -DCMAKE_BUILD_TYPE=Release -DFIELD_DISPATCH_STATIC_WINDOWS=ON
cmake --build build/standalone --parallel
ctest --test-dir build/standalone --output-on-failure
New-Item -ItemType Directory -Force out | Out-Null
Copy-Item build/standalone/field_dispatch.exe out/FieldDispatch.exe
```

Результат сборки находится в `build/standalone/field_dispatch.exe`.

## Динамическая сборка для разработки

Команды ниже проверены с Qt 6.11.0 и GCC из MSYS2 UCRT64. Запускай их в PowerShell из корня проекта. Если MSYS2 установлен в другом месте, подставь фактические пути к Qt и `mingw32-make.exe`.

```powershell
$qtRoot = 'C:\msys64\ucrt64'
$make = 'C:/msys64/mingw64/bin/mingw32-make.exe'
$env:Path = "$qtRoot\bin;$env:Path"

cmake -S . -B build/release -G 'MinGW Makefiles' "-DCMAKE_PREFIX_PATH=$qtRoot" "-DCMAKE_MAKE_PROGRAM=$make" "-DCMAKE_CXX_COMPILER=$qtRoot/bin/g++.exe" -DCMAKE_BUILD_TYPE=Release
cmake --build build/release --parallel
ctest --test-dir build/release --output-on-failure
.\build\release\field_dispatch.exe
```

CTest проверяет маршрутизацию, миграцию старой схемы SQLite, сохранение заметки после повторного открытия базы и откат частично выполненного импорта CSV. Для сборки только алгоритма и его тестов можно задать `-DFIELD_DISPATCH_BUILD_APP=OFF` в отдельном каталоге сборки.

## Демонстрация

1. На вкладке **Обзор** нажми **Демоданные** в пустой базе. На графиках появятся 27 заявок за неделю, а в CRM — 15 клиентов.
2. Открой раздел **Клиенты** и выбери Алёну Козлову. На вкладке **Заметки** есть пример записи, а на вкладке **Заявки** в её карточке видны дата, адрес и статус каждого выезда. Выбери строку и нажми **Открыть заявку** или дважды щёлкни по строке.
3. Перейди в **Заявки**, выбери 27.11.2026 и нажми **Рассчитать маршрут**. Пунктир показывает исходный порядок заявок, сплошная линия — порядок после расчёта. Можно выделить несколько строк для расчёта по выбранным заявкам.

Для 12 выездов на 27.11.2026 длина сокращается с **184,65 до 64,07 км**. Расстояния считаются по прямой с возвращением на базу в точке `(0, 0)`.

Модуль маршрутизации использует ближайшего соседа и улучшает результат методом 2-opt. Расчёт работает в фоновом потоке. Если результат не короче исходного, сохраняется первоначальный порядок.

При первом запуске новой версии существующие заявки автоматически связываются с карточками клиентов. Путь к базе остаётся тем же.

## Импорт CSV

Шаблон есть в [data/demo.csv](data/demo.csv). Файл должен быть в UTF-8 с заголовком `client,address,date,status,x,y`. Дата записывается в формате `YYYY-MM-DD`, статус — `pending`, `in_progress` или `done`. Координаты указываются в километрах относительно базы с точкой в качестве десятичного разделителя. Если в файле есть ошибка, вся операция импорта отменяется.
