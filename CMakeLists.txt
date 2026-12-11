cmake_minimum_required(VERSION 3.24)
project(WinWarden VERSION 0.3.6 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
option(ZERODAY_BUILD_GUI "Build the Qt Quick desktop shell" ON)
include(CTest)

add_library(zeroday_core STATIC src/core/domain.cpp src/core/file_rules.cpp src/core/scan_profiles.cpp
    src/core/resource_policy.cpp src/core/notification_policy.cpp src/core/html_report.cpp
    src/core/storage_usage.cpp src/core/protected_locations.cpp src/core/duplicates.cpp src/core/cleanup_policy.cpp src/core/docker_cleanup.cpp
    src/core/dependency_folders.cpp src/core/leftovers.cpp src/core/package_rules.cpp src/core/removal_policy.cpp src/core/schedule.cpp src/core/watch_policy.cpp src/core/maintenance.cpp src/core/repair_wizard.cpp)
target_include_directories(zeroday_core PUBLIC src)
if(MSVC)
    target_compile_options(zeroday_core PRIVATE /W4 /permissive- /utf-8)
else()
    target_compile_options(zeroday_core PRIVATE -Wall -Wextra -Wpedantic)
endif()

if(BUILD_TESTING)
    add_executable(zeroday_core_tests tests/core_tests.cpp)
    target_link_libraries(zeroday_core_tests PRIVATE zeroday_core)
    add_test(NAME core_policy_and_counts COMMAND zeroday_core_tests)
    add_executable(zeroday_report_tests tests/report_tests.cpp)
    target_link_libraries(zeroday_report_tests PRIVATE zeroday_core)
    target_compile_definitions(zeroday_report_tests PRIVATE ZERODAY_GOLDEN_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/golden")
    if(MSVC)
        target_compile_options(zeroday_report_tests PRIVATE /W4 /permissive- /utf-8)
    endif()
    add_test(NAME html_report_rendering COMMAND zeroday_report_tests)
    add_executable(zeroday_cleanup_tests tests/core_cleanup_tests.cpp)
    target_link_libraries(zeroday_cleanup_tests PRIVATE zeroday_core)
    if(MSVC)
        target_compile_options(zeroday_cleanup_tests PRIVATE /W4 /permissive- /utf-8)
    endif()
    add_test(NAME core_cleanup_catalog COMMAND zeroday_cleanup_tests)
    add_executable(zeroday_dependency_tests tests/core_dependency_tests.cpp)
    target_link_libraries(zeroday_dependency_tests PRIVATE zeroday_core)
    if(MSVC)
        target_compile_options(zeroday_dependency_tests PRIVATE /W4 /permissive- /utf-8)
    endif()
    add_test(NAME core_dependency_folders COMMAND zeroday_dependency_tests)
    add_executable(zeroday_leftover_tests tests/core_leftover_tests.cpp)
    target_link_libraries(zeroday_leftover_tests PRIVATE zeroday_core)
    if(MSVC)
        target_compile_options(zeroday_leftover_tests PRIVATE /W4 /permissive- /utf-8)
    endif()
    add_test(NAME core_leftovers COMMAND zeroday_leftover_tests)
    add_executable(zeroday_package_tests tests/core_package_tests.cpp)
    target_link_libraries(zeroday_package_tests PRIVATE zeroday_core)
    if(MSVC)
        target_compile_options(zeroday_package_tests PRIVATE /W4 /permissive- /utf-8)
    endif()
    add_test(NAME core_package_rules COMMAND zeroday_package_tests)
    add_executable(zeroday_removal_tests tests/core_removal_tests.cpp)
    target_link_libraries(zeroday_removal_tests PRIVATE zeroday_core)
    if(MSVC)
        target_compile_options(zeroday_removal_tests PRIVATE /W4 /permissive- /utf-8)
    endif()
    add_test(NAME core_removal_policy COMMAND zeroday_removal_tests)
    add_executable(zeroday_schedule_tests tests/core_schedule_tests.cpp)
    target_link_libraries(zeroday_schedule_tests PRIVATE zeroday_core)
    if(MSVC)
        target_compile_options(zeroday_schedule_tests PRIVATE /W4 /permissive- /utf-8)
    endif()
    add_test(NAME core_schedule_policy COMMAND zeroday_schedule_tests)
    add_executable(zeroday_watch_tests tests/core_watch_tests.cpp)
    target_link_libraries(zeroday_watch_tests PRIVATE zeroday_core)
    if(MSVC)
        target_compile_options(zeroday_watch_tests PRIVATE /W4 /permissive- /utf-8)
    endif()
    add_test(NAME core_watch_policy COMMAND zeroday_watch_tests)
    add_executable(zeroday_maintenance_tests tests/core_maintenance_tests.cpp)
    target_link_libraries(zeroday_maintenance_tests PRIVATE zeroday_core)
    if(MSVC)
        target_compile_options(zeroday_maintenance_tests PRIVATE /W4 /permissive- /utf-8)
    endif()
    add_test(NAME core_maintenance_policy COMMAND zeroday_maintenance_tests)
    add_executable(zeroday_repair_tests tests/core_repair_tests.cpp)
    target_link_libraries(zeroday_repair_tests PRIVATE zeroday_core)
    if(MSVC)
        target_compile_options(zeroday_repair_tests PRIVATE /W4 /permissive- /utf-8)
    endif()
    add_test(NAME core_repair_policy COMMAND zeroday_repair_tests)
endif()

if(ZERODAY_BUILD_GUI)
    find_package(Qt6 6.8 REQUIRED COMPONENTS Core Gui Qml Quick QuickControls2 QuickDialogs2 Sql Network Svg)
    qt_standard_project_setup(REQUIRES 6.8)
    add_library(zeroday_backend OBJECT
        src/app/ui_state.cpp
        src/app/ui_state.hpp
        src/app/database.cpp
        src/app/database.hpp
        src/app/scan_controller.cpp
        src/app/scan_controller.hpp
        src/app/investigation_controller.cpp
        src/app/investigation_controller.hpp
        src/app/response_controller.cpp
        src/app/response_controller.hpp
        src/app/job_runner.cpp
        src/app/job_runner.hpp
        src/app/elevation.cpp
        src/app/elevation.hpp
        src/app/notifications.cpp
        src/app/notifications.hpp
        src/app/html_export.cpp
        src/app/html_export.hpp
        src/app/storage_controller.cpp
        src/app/workspace_migration.cpp
        src/app/brand_icon.cpp
        src/app/brand_icon.hpp
        src/app/workspace_migration.hpp
        src/app/storage_controller.hpp
        src/app/duplicate_scan.cpp
        src/app/duplicate_scan.hpp
        src/app/duplicate_controller.cpp
        src/app/duplicate_controller.hpp
        src/app/cleanup_scan.cpp
        src/app/cleanup_scan.hpp
        src/app/cleanup_controller.cpp
        src/app/docker_controller.cpp
        src/app/cleanup_controller.hpp
        src/app/dependency_scan.cpp
        src/app/dependency_scan.hpp
        src/app/dependency_controller.cpp
        src/app/dependency_controller.hpp
        src/app/leftover_scan.cpp
        src/app/leftover_scan.hpp
        src/app/leftover_controller.cpp
        src/app/leftover_controller.hpp
        src/app/package_scan.cpp
        src/app/package_scan.hpp
        src/app/package_findings.cpp
        src/app/package_findings.hpp
        src/app/package_controller.cpp
        src/app/package_controller.hpp
        src/app/removal_controller.cpp
        src/app/removal_controller.hpp
        src/app/schedule_controller.cpp
        src/app/schedule_controller.hpp
        src/app/startup_entry.cpp
        src/app/startup_entry.hpp
        src/app/watch_controller.cpp
        src/app/watch_controller.hpp
        src/app/maintenance_controller.cpp
        src/app/maintenance_controller.hpp
        src/app/backup_controller.cpp
        src/app/backup_controller.hpp
        src/platform/maintenance_runner.cpp
        src/platform/maintenance_runner.hpp
        src/app/indicator_store.cpp
        src/app/geo_store.cpp
        src/platform/local_paths.cpp
        src/platform/folder_watch.cpp
        src/platform/system_state.cpp
        src/platform/file_probe.cpp
        src/platform/file_signature.cpp
        src/platform/system_profile.cpp
        src/platform/storage_walk.cpp
        src/platform/scan_exclusions.cpp
        src/platform/scan_exclusions.hpp
        src/platform/dir_listing.cpp
        src/platform/cleanup_probe.cpp
        src/platform/leftover_sources.cpp
        src/platform/docker_cli.cpp
        src/platform/content_hash.cpp
        src/platform/bounded_read.cpp
        src/platform/explorer.cpp
        src/platform/patterns.cpp
        src/platform/registry.cpp
        src/platform/browser.cpp
        src/platform/host.cpp
        src/platform/dns_events.cpp
        src/platform/network.cpp
        src/response/response_service.cpp
        src/response/removal_service.cpp
        src/response/registry_backup.cpp
    )
    target_include_directories(zeroday_backend PUBLIC src)
    target_link_libraries(zeroday_backend PUBLIC zeroday_core Qt6::Core Qt6::Gui Qt6::Sql Qt6::Network)
    set(ZERODAY_YARAX_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/dependencies/yara-x/1.21.0" CACHE PATH "Optional pinned YARA-X C API kit")
    if(WIN32 AND EXISTS "${ZERODAY_YARAX_ROOT}/yara_x_capi.dll.lib")
        file(SHA256 "${ZERODAY_YARAX_ROOT}/yara_x_capi.dll" zeroday_yarax_hash)
        if(NOT zeroday_yarax_hash STREQUAL "8566a23d8df2bd76570caf36e5587e8bc8a1e6b32f84cf88f59d2b753bb8e4ab")
            message(FATAL_ERROR "YARA-X DLL differs from pinned 1.21.0. Inspect the dependency kit.")
        endif()
        target_include_directories(zeroday_backend PRIVATE "${ZERODAY_YARAX_ROOT}")
        target_compile_definitions(zeroday_backend PRIVATE ZERODAY_HAVE_YARAX=1)
        target_link_libraries(zeroday_backend PUBLIC "${ZERODAY_YARAX_ROOT}/yara_x_capi.dll.lib")
        configure_file("${ZERODAY_YARAX_ROOT}/yara_x_capi.dll" "${CMAKE_CURRENT_BINARY_DIR}/yara_x_capi.dll" COPYONLY)
        message(STATUS "Optional YARA-X 1.21.0 pattern engine enabled")
    else()
        message(STATUS "Optional YARA-X engine unavailable; pattern checks disabled")
    endif()
    if(WIN32)
        target_link_libraries(zeroday_backend PUBLIC user32 advapi32 iphlpapi ws2_32 crypt32 shell32 ole32 uuid wevtapi wintrust dxgi)
    endif()
    if(MSVC)
        target_compile_options(zeroday_backend PRIVATE /W4 /permissive- /utf-8)
    endif()
    # Qt Widgets is linked into the executable only, for QSystemTrayIcon (Windows tray and
    # pop-ups, PLAN.md §13). The backend and the test runners stay widget-free.
    find_package(Qt6 6.8 REQUIRED COMPONENTS Widgets)
    qt_add_executable(zeroday_scanner src/app/main.cpp src/app/tray.cpp src/app/tray.hpp
        src/app/window_chrome.cpp src/app/window_chrome.hpp)
    set_source_files_properties(qml/Main.qml PROPERTIES QT_RESOURCE_ALIAS Main.qml)
    set_source_files_properties(qml/Theme.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE QT_RESOURCE_ALIAS Theme.qml)
    file(GLOB_RECURSE zeroday_qml CONFIGURE_DEPENDS qml/*.qml qml/*.js)
    foreach(qml_file IN LISTS zeroday_qml)
        file(RELATIVE_PATH qml_alias "${CMAKE_CURRENT_SOURCE_DIR}/qml" "${qml_file}")
        set_source_files_properties("${qml_file}" PROPERTIES QT_RESOURCE_ALIAS "${qml_alias}")
    endforeach()
    # Retain compiled QML bytecode without Qt 6.8 AOT template warnings on MSVC 18.
    set_target_properties(zeroday_scanner PROPERTIES QT_QMLCACHEGEN_ARGUMENTS "--only-bytecode")
    qt_add_qml_module(zeroday_scanner
        URI ZeroDayScanner
        VERSION 1.0
        QML_FILES ${zeroday_qml}
    )
    qt_add_resources(zeroday_backend storage_resources
        PREFIX "/storage"
        BASE src/storage
        FILES src/storage/001_initial.sql src/storage/002_reports.sql src/storage/003_trust.sql src/storage/004_jobs.sql src/storage/005_hash_cache.sql src/storage/006_notifications.sql src/storage/007_cleanup_journal.sql src/storage/008_schedules.sql src/storage/009_watched_folders.sql src/storage/010_maintenance_runs.sql src/storage/011_maintenance_repairs.sql src/storage/012_installed_apps.sql
    )
    qt_add_resources(zeroday_backend indicator_resources PREFIX "/indicators"
        BASE assets/indicators FILES assets/indicators/adfection_iocs.txt assets/indicators/package_iocs.txt)
    qt_add_resources(zeroday_backend cleanup_resources PREFIX "/cleanup"
        BASE assets/cleanup FILES assets/cleanup/rules.json)
    qt_add_resources(zeroday_backend map_resources PREFIX "/map"
        BASE assets/map FILES assets/map/land.geojson)
    qt_add_resources(zeroday_backend pattern_resources PREFIX "/patterns" BASE third_party/candiru
        FILES third_party/candiru/apt_candiru.yar third_party/candiru/win_devilstongue_auto.yar third_party/candiru/PROVENANCE.json)
    qt_add_resources(zeroday_scanner brand_resources
        PREFIX "/brand"
        BASE assets/brand
        FILES
            assets/brand/winwarden-mark.svg
            assets/brand/winwarden-logo.png
            assets/brand/winwarden-mark.png
            assets/brand/winwarden.ico
            assets/brand/winwarden-mark-dark.png
            assets/brand/winwarden-dark.ico
    )
    qt_add_resources(zeroday_backend ui_assets PREFIX "/ui" BASE assets FILES assets/fonts/IBMPlexSans.ttf)
    target_include_directories(zeroday_scanner PRIVATE src)
    target_link_libraries(zeroday_scanner PRIVATE
        zeroday_backend Qt6::Qml Qt6::Quick Qt6::QuickControls2 Qt6::QuickDialogs2 Qt6::Svg Qt6::Widgets)
    # The app is WinWarden.exe; internal target, namespace and test names keep the zeroday prefix.
    set_target_properties(zeroday_scanner PROPERTIES WIN32_EXECUTABLE TRUE OUTPUT_NAME WinWarden)
    if(WIN32)
        target_sources(zeroday_scanner PRIVATE assets/brand/winwarden.rc)
        target_link_libraries(zeroday_scanner PRIVATE dwmapi user32 shell32)
    endif()
    if(MSVC)
        target_compile_options(zeroday_scanner PRIVATE /W4 /permissive- /utf-8)
    endif()
    if(BUILD_TESTING)
        # Use the selected kit, not a developer's shell or a sibling app's deployment.
        get_target_property(zeroday_qmake Qt6::qmake IMPORTED_LOCATION)
        execute_process(COMMAND "${zeroday_qmake}" -query QT_INSTALL_PLUGINS
            OUTPUT_VARIABLE zeroday_test_plugins OUTPUT_STRIP_TRAILING_WHITESPACE
            COMMAND_ERROR_IS_FATAL ANY)
        execute_process(COMMAND "${zeroday_qmake}" -query QT_INSTALL_QML
            OUTPUT_VARIABLE zeroday_test_qml OUTPUT_STRIP_TRAILING_WHITESPACE
            COMMAND_ERROR_IS_FATAL ANY)
        qt_add_executable(zeroday_ui_tests tests/ui_layout_tests.cpp)
        qt_add_executable(zeroday_backend_tests tests/backend_tests.cpp)
        target_link_libraries(zeroday_backend_tests PRIVATE zeroday_backend)
        target_compile_definitions(zeroday_backend_tests PRIVATE ZERODAY_TEST_PLUGIN_DIR="${zeroday_test_plugins}")
        # Test-only stand-in for DISM/sfc/chkdsk (the real tools are never run by tests).
        add_executable(zeroday_maintenance_helper tests/maintenance_helper.cpp)
        if(MSVC)
            target_compile_options(zeroday_maintenance_helper PRIVATE /W4 /permissive- /utf-8)
        endif()
        add_dependencies(zeroday_backend_tests zeroday_maintenance_helper)
        target_compile_definitions(zeroday_backend_tests PRIVATE ZERODAY_MAINTENANCE_HELPER="$<TARGET_FILE:zeroday_maintenance_helper>")
        if(MSVC)
            target_compile_options(zeroday_backend_tests PRIVATE /utf-8)
        endif()
        # About 60 s on the development PC; shared CI runners are slower.
        add_test(NAME backend_synthetic_fixtures COMMAND zeroday_backend_tests)
        set_tests_properties(backend_synthetic_fixtures PROPERTIES
            ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>" TIMEOUT 300)
        target_include_directories(zeroday_ui_tests PRIVATE src)
        target_link_libraries(zeroday_ui_tests PRIVATE zeroday_backend Qt6::Core Qt6::Gui
            Qt6::Qml Qt6::Quick Qt6::QuickControls2 Qt6::Sql)
        target_compile_definitions(zeroday_ui_tests PRIVATE
            ZERODAY_QML_SOURCE="${CMAKE_CURRENT_SOURCE_DIR}/qml/Main.qml"
            ZERODAY_TEST_PLUGIN_DIR="${zeroday_test_plugins}"
            ZERODAY_TEST_QML_DIR="${zeroday_test_qml}")
        if(MSVC)
            target_compile_options(zeroday_ui_tests PRIVATE /utf-8)
        endif()
        qt_add_resources(zeroday_ui_tests test_brand_resources
            PREFIX "/brand" BASE assets/brand
            FILES assets/brand/winwarden-logo.png assets/brand/winwarden-mark.png assets/brand/winwarden-mark-dark.png)
        add_test(NAME responsive_qml_layout COMMAND zeroday_ui_tests)
        add_test(NAME responsive_qml_highdpi COMMAND zeroday_ui_tests)
        add_test(NAME responsive_qml_125pct COMMAND zeroday_ui_tests)
        add_test(NAME responsive_qml_200pct COMMAND zeroday_ui_tests)
        # 544 scenarios each render and check every visible layout for overlaps; 200% takes longest.
        set_tests_properties(responsive_qml_layout responsive_qml_highdpi responsive_qml_125pct responsive_qml_200pct PROPERTIES
            ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>"
            TIMEOUT 420)
        set_property(TEST responsive_qml_layout PROPERTY ENVIRONMENT "QT_SCALE_FACTOR=1")
        set_property(TEST responsive_qml_highdpi PROPERTY ENVIRONMENT "QT_SCALE_FACTOR=1.5")
        set_property(TEST responsive_qml_125pct PROPERTY ENVIRONMENT "QT_SCALE_FACTOR=1.25")
        set_property(TEST responsive_qml_200pct PROPERTY ENVIRONMENT "QT_SCALE_FACTOR=2")
    endif()
    install(TARGETS zeroday_scanner RUNTIME DESTINATION bin BUNDLE DESTINATION .)
endif()
