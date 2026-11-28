cmake_minimum_required(VERSION 3.21)
project(FieldDispatch VERSION 0.1.0 LANGUAGES CXX)

option(FIELD_DISPATCH_BUILD_APP "Build the Qt Widgets application" ON)
option(FIELD_DISPATCH_STATIC_WINDOWS "Build a standalone Windows executable using static Qt" OFF)

if(FIELD_DISPATCH_STATIC_WINDOWS AND NOT WIN32)
    message(FATAL_ERROR "FIELD_DISPATCH_STATIC_WINDOWS is supported only for Windows targets.")
endif()

if(FIELD_DISPATCH_STATIC_WINDOWS AND MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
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
    if(FIELD_DISPATCH_STATIC_WINDOWS)
        # Find only the plugins registered by the application.
        set(QT_SKIP_AUTO_PLUGIN_INCLUSION ON)
        if(MINGW)
            set(CMAKE_FIND_LIBRARY_SUFFIXES .a)
            set(OPENSSL_USE_STATIC_LIBS TRUE)
            set(ZLIB_USE_STATIC_LIBS TRUE)
            # MSYS2's HarfBuzz CMake config points to its DLL import library.
            set(CMAKE_DISABLE_FIND_PACKAGE_harfbuzz TRUE)
            list(APPEND PKG_CONFIG_ARGN --static)
        endif()
    endif()

    find_package(Qt6 REQUIRED COMPONENTS Widgets Sql Concurrent)
    if(FIELD_DISPATCH_STATIC_WINDOWS)
        get_target_property(qt_core_library_type Qt6::Core TYPE)
        if(NOT qt_core_library_type STREQUAL "STATIC_LIBRARY")
            message(FATAL_ERROR "A static Qt SDK is required. Point CMAKE_PREFIX_PATH at its install prefix.")
        endif()
    endif()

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
    )

    if(FIELD_DISPATCH_STATIC_WINDOWS)
        find_package(Qt6QWindowsIntegrationPlugin CONFIG REQUIRED
            PATHS "${Qt6Gui_DIR}" NO_DEFAULT_PATH
        )
        find_package(Qt6QSQLiteDriverPlugin CONFIG REQUIRED
            PATHS "${Qt6Sql_DIR}" NO_DEFAULT_PATH
        )
        target_link_libraries(field_dispatch PRIVATE
            Qt6::QWindowsIntegrationPlugin Qt6::QSQLiteDriverPlugin
        )
        target_compile_definitions(field_dispatch PRIVATE FIELD_DISPATCH_STATIC_WINDOWS)
        if(MINGW)
            target_link_options(field_dispatch PRIVATE -static)
        endif()
    endif()
endif()

include(CTest)
if(BUILD_TESTING)
    add_executable(route_test tests/route_test.cpp)
    target_link_libraries(route_test PRIVATE dispatch_route)
    add_test(NAME dispatch_route COMMAND route_test)

    if(FIELD_DISPATCH_BUILD_APP)
        add_executable(storage_test tests/storage_test.cpp)
        target_link_libraries(storage_test PRIVATE dispatch_storage)
        if(FIELD_DISPATCH_STATIC_WINDOWS)
            target_link_libraries(storage_test PRIVATE Qt6::QSQLiteDriverPlugin)
            target_compile_definitions(storage_test PRIVATE FIELD_DISPATCH_STATIC_WINDOWS)
            if(MINGW)
                target_link_options(storage_test PRIVATE -static)
            endif()
        endif()
        add_test(NAME dispatch_storage COMMAND storage_test)
    endif()
endif()
