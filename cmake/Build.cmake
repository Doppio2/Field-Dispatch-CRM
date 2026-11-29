cmake_minimum_required(VERSION 3.21)

get_filename_component(project_dir "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
find_program(ninja NAMES ninja ninja-build REQUIRED)

set(qt_tag "v6.8.3")
set(qt_commit "c07c2d5a527a644d36e7853d55132ae38921682f")
set(qt_source "${project_dir}/.tools/qtbase-${qt_tag}")
set(qt_options
    -DBUILD_SHARED_LIBS=OFF
    -DFEATURE_cxx20=ON
    -DFEATURE_sql_sqlite=ON
    -DFEATURE_system_sqlite=OFF
    -DINPUT_opengl=no
    -DQT_BUILD_EXAMPLES=OFF
    -DQT_BUILD_TESTS=OFF
)

if(CMAKE_HOST_WIN32)
    find_program(cxx NAMES cl REQUIRED)
    set(cc "${cxx}")
    set(platform windows)
    set(toolset "$ENV{VCToolsVersion}")
    # Older Windows SDKs use pre-C++20 coroutines in their C++/WinRT headers.
    list(APPEND qt_options -DFEATURE_static_runtime=ON -DFEATURE_cpp_winrt=OFF)
elseif(CMAKE_HOST_SYSTEM_NAME STREQUAL "Linux")
    find_program(cc NAMES clang REQUIRED)
    find_program(cxx NAMES clang++ REQUIRED)
    set(platform linux)
    execute_process(
        COMMAND "${cxx}" -dumpversion
        OUTPUT_VARIABLE toolset
        OUTPUT_STRIP_TRAILING_WHITESPACE
        COMMAND_ERROR_IS_FATAL ANY
    )
    list(APPEND qt_options -DFEATURE_xcb=ON)
else()
    message(FATAL_ERROR "The build scripts support Windows and Linux.")
endif()

set(qt_dir "${project_dir}/.tools/qt-${qt_tag}/${platform}/${toolset}")
set(qt_prefix "${qt_dir}/install")
set(qt_package "${qt_prefix}/lib/cmake/Qt6")
set(app_build "${project_dir}/build/${platform}/${toolset}")

if(NOT EXISTS "${qt_prefix}/.fielddispatch-ready" OR NOT EXISTS "${qt_package}/Qt6Config.cmake")
    find_program(git NAMES git REQUIRED)
    if(NOT EXISTS "${qt_source}/.git")
        message(STATUS "Downloading Qt Base ${qt_tag}")
        file(MAKE_DIRECTORY "${project_dir}/.tools")
        execute_process(
            COMMAND "${git}" clone --depth 1 --branch "${qt_tag}" https://github.com/qt/qtbase.git "${qt_source}"
            WORKING_DIRECTORY "${project_dir}"
            COMMAND_ERROR_IS_FATAL ANY
        )
    endif()

    execute_process(
        COMMAND "${git}" rev-parse HEAD
        WORKING_DIRECTORY "${qt_source}"
        OUTPUT_VARIABLE checkout
        OUTPUT_STRIP_TRAILING_WHITESPACE
        COMMAND_ERROR_IS_FATAL ANY
    )
    if(NOT checkout STREQUAL qt_commit)
        message(FATAL_ERROR "Unexpected Qt revision in ${qt_source}. Expected ${qt_commit}.")
    endif()

    message(STATUS "Building static Qt Base ${qt_tag}")
    execute_process(
        COMMAND "${CMAKE_COMMAND}" -S "${qt_source}" -B "${qt_dir}/build" -G Ninja
            "-DCMAKE_MAKE_PROGRAM=${ninja}" "-DCMAKE_C_COMPILER=${cc}" "-DCMAKE_CXX_COMPILER=${cxx}"
            -DCMAKE_BUILD_TYPE=Release "-DCMAKE_INSTALL_PREFIX=${qt_prefix}" ${qt_options}
        COMMAND_ERROR_IS_FATAL ANY
    )
    execute_process(COMMAND "${CMAKE_COMMAND}" --build "${qt_dir}/build" --parallel 6 COMMAND_ERROR_IS_FATAL ANY)
    execute_process(COMMAND "${CMAKE_COMMAND}" --install "${qt_dir}/build" COMMAND_ERROR_IS_FATAL ANY)
    file(WRITE "${qt_prefix}/.fielddispatch-ready" "${qt_commit}\n")
endif()

message(STATUS "Building FieldDispatch CRM")
execute_process(
    COMMAND "${CMAKE_COMMAND}" -S "${project_dir}" -B "${app_build}" -G Ninja
        "-DCMAKE_MAKE_PROGRAM=${ninja}" "-DCMAKE_CXX_COMPILER=${cxx}"
        -DCMAKE_BUILD_TYPE=Release -DFIELD_DISPATCH_BUILD_APP=ON -DBUILD_TESTING=ON
        "-DCMAKE_PREFIX_PATH=${qt_prefix}" "-DQt6_DIR=${qt_package}"
    COMMAND_ERROR_IS_FATAL ANY
)
execute_process(COMMAND "${CMAKE_COMMAND}" --build "${app_build}" --parallel 6 COMMAND_ERROR_IS_FATAL ANY)
execute_process(COMMAND "${CMAKE_CTEST_COMMAND}" --test-dir "${app_build}" --output-on-failure COMMAND_ERROR_IS_FATAL ANY)

if(CMAKE_HOST_WIN32)
    set(exe_suffix ".exe")
endif()
message(STATUS "Built ${app_build}/field_dispatch${exe_suffix}")
