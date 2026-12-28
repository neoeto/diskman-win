cmake_minimum_required(VERSION 3.25)
project(DiskMan VERSION 0.1.0 LANGUAGES CXX)

set(DISKMAN_RELEASE_VERSION "${PROJECT_VERSION}" CACHE STRING "Display version for release builds")
if(NOT DISKMAN_RELEASE_VERSION MATCHES "^[0-9]+\\.[0-9]+\\.[0-9]+(-[0-9A-Za-z]+([.-][0-9A-Za-z]+)*)?$")
    message(FATAL_ERROR "Invalid DISKMAN_RELEASE_VERSION: ${DISKMAN_RELEASE_VERSION}")
endif()

if(NOT WIN32)
    message(FATAL_ERROR "DiskMan currently targets Windows 10 and Windows 11.")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
option(DISKMAN_BUILD_DESKTOP "Build the Qt Quick desktop application" ON)
option(DISKMAN_BUILD_TESTS "Build the core tests" ON)

add_library(diskman_core STATIC
    src/platform/windows/VolumeProvider.cpp
    src/core/VolumeInfo.cpp
    src/core/DirectoryScanner.cpp
    src/core/NtfsMft.cpp
    src/core/FileAnalysis.cpp
    src/platform/windows/DirectoryScannerWin.cpp
    src/platform/windows/NtfsMftWin.cpp
    src/platform/windows/FileActionsWin.cpp
    src/platform/windows/CleanupWin.cpp
)
find_package(Threads REQUIRED)
target_link_libraries(diskman_core PUBLIC Threads::Threads shell32 ole32 uuid)
target_include_directories(diskman_core PUBLIC src)
target_compile_definitions(diskman_core PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
if(MSVC)
    target_compile_options(diskman_core PRIVATE /W4 /permissive- /utf-8)
endif()

add_executable(diskman-cli apps/cli/main.cpp)
target_link_libraries(diskman-cli PRIVATE diskman_core shell32)
if(MSVC)
    target_compile_options(diskman-cli PRIVATE /utf-8)
endif()
if(MINGW)
    # The CLI is a standalone tool (no Qt). Avoid depending on a runner's
    # MinGW runtime DLLs, including the threading runtime.
    target_link_options(diskman-cli PRIVATE -static -static-libgcc -static-libstdc++)
endif()

if(DISKMAN_BUILD_DESKTOP)
    find_package(Qt6 6.8 REQUIRED COMPONENTS Quick QuickControls2 Concurrent)
    qt_standard_project_setup(REQUIRES 6.8)
    qt_add_executable(DiskMan WIN32
        apps/desktop/main.cpp
        ui/models/VolumeModel.cpp
        ui/models/VolumeModel.h
        ui/models/ScanModel.cpp
        ui/models/ScanModel.h
        ui/models/CleanupModel.cpp
        ui/models/CleanupModel.h
    )
    set_source_files_properties(ui/qml/Main.qml PROPERTIES QT_RESOURCE_ALIAS Main.qml)
    set_source_files_properties(ui/qml/AnalysisPage.qml PROPERTIES QT_RESOURCE_ALIAS AnalysisPage.qml)
    set_source_files_properties(ui/qml/AnalysisChart.qml PROPERTIES QT_RESOURCE_ALIAS AnalysisChart.qml)
    set_source_files_properties(ui/qml/CleanupPage.qml PROPERTIES QT_RESOURCE_ALIAS CleanupPage.qml)
    qt_add_qml_module(DiskMan
        URI DiskMan
        VERSION 1.0
        QML_FILES
            ui/qml/Main.qml
            ui/qml/AnalysisPage.qml
            ui/qml/AnalysisChart.qml
            ui/qml/CleanupPage.qml
    )
    target_include_directories(DiskMan PRIVATE ui/models)
    target_compile_definitions(DiskMan PRIVATE DISKMAN_RELEASE_VERSION="${DISKMAN_RELEASE_VERSION}")
    target_link_libraries(DiskMan PRIVATE diskman_core Qt6::Quick Qt6::QuickControls2 Qt6::Concurrent)
    if(MSVC)
        target_compile_options(DiskMan PRIVATE /utf-8)
    endif()
endif()

if(DISKMAN_BUILD_TESTS)
    enable_testing()
    add_executable(diskman-core-tests tests/VolumeTests.cpp)
    target_link_libraries(diskman-core-tests PRIVATE diskman_core)
    add_test(NAME volume-tests COMMAND diskman-core-tests)
    add_executable(diskman-scan-tests tests/ScanTests.cpp)
    target_link_libraries(diskman-scan-tests PRIVATE diskman_core)
    add_test(NAME scan-tests COMMAND diskman-scan-tests)
    add_executable(diskman-mft-tests tests/NtfsMftTests.cpp)
    target_link_libraries(diskman-mft-tests PRIVATE diskman_core)
    add_test(NAME mft-tests COMMAND diskman-mft-tests)
    add_executable(diskman-file-analysis-tests tests/FileAnalysisTests.cpp)
    target_link_libraries(diskman-file-analysis-tests PRIVATE diskman_core)
    add_test(NAME file-analysis-tests COMMAND diskman-file-analysis-tests)
    add_executable(diskman-file-actions-tests tests/FileActionsTests.cpp)
    target_link_libraries(diskman-file-actions-tests PRIVATE diskman_core)
    add_test(NAME file-actions-tests COMMAND diskman-file-actions-tests)
    add_executable(diskman-cleanup-tests tests/CleanupTests.cpp)
    target_link_libraries(diskman-cleanup-tests PRIVATE diskman_core)
    add_test(NAME cleanup-tests COMMAND diskman-cleanup-tests)
    set_tests_properties(cleanup-tests PROPERTIES WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}")
endif()
