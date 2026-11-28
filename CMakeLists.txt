cmake_minimum_required(VERSION 3.21)
option(FIELD_DISPATCH_BUILD_APP "Build the Qt Widgets application" ON)

if(FIELD_DISPATCH_BUILD_APP AND CMAKE_HOST_SYSTEM_NAME STREQUAL "Linux"
        AND NOT DEFINED CMAKE_CXX_COMPILER AND NOT DEFINED CMAKE_TOOLCHAIN_FILE
        AND "$ENV{CXX}" STREQUAL "" AND "$ENV{CMAKE_TOOLCHAIN_FILE}" STREQUAL "")
    find_program(clang_cxx NAMES clang++ REQUIRED)
    set(CMAKE_CXX_COMPILER "${clang_cxx}")
endif()

project(FieldDispatch VERSION 0.1.0 LANGUAGES CXX)

if(FIELD_DISPATCH_BUILD_APP)
    if(WIN32)
        if(NOT CMAKE_CXX_COMPILER_ID STREQUAL "MSVC")
            message(FATAL_ERROR "The Windows app requires MSVC. Configure with the windows-msvc preset.")
        endif()
        set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
        set(qt_platform_plugin QWindowsIntegrationPlugin)
    elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        if(NOT CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
            message(FATAL_ERROR "The Linux app requires Clang. Configure with the linux-clang preset.")
        endif()
        set(qt_platform_plugin QXcbIntegrationPlugin)
    else()
        message(FATAL_ERROR "The Qt application targets Windows and Linux.")
    endif()
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(MSVC)
    add_compile_options(/W4 /utf-8)
else()
    add_compile_options(-Wall -Wextra -Wpedantic)
endif()

add_library(dispatch_route STATIC src/route.cpp)
target_include_directories(dispatch_route PUBLIC src)

if(FIELD_DISPATCH_BUILD_APP)
    # Load only the platform and SQLite plugins registered by the application.
    set(QT_SKIP_AUTO_PLUGIN_INCLUSION ON)
    find_package(Qt6 REQUIRED COMPONENTS Widgets Sql Concurrent)
    get_target_property(qt_core_library_type Qt6::Core TYPE)
    if(NOT qt_core_library_type STREQUAL "STATIC_LIBRARY")
        message(FATAL_ERROR "A static Qt 6 SDK is required. Set CMAKE_PREFIX_PATH to its install prefix.")
    endif()
    find_package(Qt6${qt_platform_plugin} CONFIG REQUIRED PATHS "${Qt6Gui_DIR}" NO_DEFAULT_PATH)
    find_package(Qt6QSQLiteDriverPlugin CONFIG REQUIRED PATHS "${Qt6Sql_DIR}" NO_DEFAULT_PATH)

    add_library(dispatch_storage STATIC src/storage.cpp)
    target_include_directories(dispatch_storage PUBLIC src)
    target_link_libraries(dispatch_storage PUBLIC Qt6::Sql)

    qt_add_executable(field_dispatch WIN32
        src/clients_page.cpp
        src/dashboard.cpp
        src/main.cpp
        src/map.cpp
        src/window.cpp
    )
    qt_add_resources(field_dispatch demo_data PREFIX "/" FILES data/demo.csv)
    target_link_libraries(field_dispatch PRIVATE
        dispatch_route dispatch_storage Qt6::Widgets Qt6::Concurrent
        Qt6::${qt_platform_plugin} Qt6::QSQLiteDriverPlugin
    )
endif()

include(CTest)
if(BUILD_TESTING)
    add_executable(route_test tests/route_test.cpp)
    target_link_libraries(route_test PRIVATE dispatch_route)
    add_test(NAME dispatch_route COMMAND route_test)

    if(FIELD_DISPATCH_BUILD_APP)
        add_executable(storage_test tests/storage_test.cpp)
        target_link_libraries(storage_test PRIVATE dispatch_storage Qt6::QSQLiteDriverPlugin)
        add_test(NAME dispatch_storage COMMAND storage_test)
    endif()
endif()
