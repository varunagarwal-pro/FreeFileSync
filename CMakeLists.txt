cmake_minimum_required(VERSION 3.24)
project(FreeFileSyncPortable VERSION 14.14.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 26)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

add_compile_definitions(
    WXINTL_NO_GETTEXT_MACRO
    wxNO_IMPLICIT_WXSTRING_ENCODING
    wxNO_IMPLICIT_WXSTRING_CONV_TO_PTR
    _FILE_OFFSET_BITS=64
    $<$<CONFIG:Release>:NDEBUG>
    MAX_SFTP_READ_SIZE=30000
    MAX_SFTP_OUTGOING_SIZE=30000
)

if(WIN32)
    enable_language(RC)
    add_compile_definitions(
        WIN32_LEAN_AND_MEAN
        NOMINMAX
        UNICODE
        _UNICODE
    )
endif()

add_compile_options(
    -O3
    -pipe
    -Wall
    -Wshadow
    -Wnon-virtual-dtor
    -Wimplicit-fallthrough
    -Wno-unused-function
    -Wno-deprecated-enum-enum-conversion
    -include ${CMAKE_CURRENT_SOURCE_DIR}/zen/i18n.h
)

include(CheckIPOSupported)
check_ipo_supported(RESULT ipo_supported OUTPUT ipo_error)
if(ipo_supported)
    set(CMAKE_INTERPROCEDURAL_OPTIMIZATION ON)
endif()

find_package(Threads REQUIRED)
find_package(PkgConfig REQUIRED)
if(WIN32)
    find_package(wxWidgets CONFIG REQUIRED COMPONENTS core base aui richtext html adv xml)
    set(WX_LIBRARIES wx::core wx::base wx::aui wx::richtext wx::html wx::adv wx::xml)
else()
    find_package(wxWidgets REQUIRED COMPONENTS std aui richtext)
    include(${wxWidgets_USE_FILE})
    set(WX_LIBRARIES ${wxWidgets_LIBRARIES})
endif()

pkg_check_modules(OPENSSL REQUIRED IMPORTED_TARGET openssl)
pkg_check_modules(CURL    REQUIRED IMPORTED_TARGET libcurl)
pkg_check_modules(IDN2    REQUIRED IMPORTED_TARGET libidn2)
pkg_check_modules(SSH2    REQUIRED IMPORTED_TARGET libssh2)
pkg_check_modules(ZLIB    REQUIRED IMPORTED_TARGET zlib)

if(UNIX AND NOT APPLE)
    pkg_check_modules(GTK3 REQUIRED IMPORTED_TARGET gtk+-3.0)
    pkg_check_modules(SELINUX QUIET IMPORTED_TARGET libselinux)
endif()

set(FFS_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/FreeFileSync/Source")
set(WIN32_PORT_DIR "${FFS_ROOT}/ext/win32/port")

# Platform-agnostic shared sources
set(FFS_SHARED_SOURCES
    "${CMAKE_CURRENT_SOURCE_DIR}/zen/argon2.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/zen/format_unit.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/zen/legacy_compiler.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/wx+/file_drop.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/wx+/graph.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/wx+/grid.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/wx+/image_resources.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/wx+/image_tools.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/wx+/popup_dlg.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/wx+/popup_dlg_generated.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/wx+/taskbar.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/wx+/tooltip.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/xBRZ/src/xbrz.cpp"
    "${FFS_ROOT}/ext/portable_paths.cpp"
    "${FFS_ROOT}/ext/ui_modernizer.cpp"
)

# Platform-specific OS layer: untouched upstream POSIX/GTK on Linux vs.
# full native Win32 Zone-3 Sovereign implementations on Windows.
if(WIN32)
    list(APPEND FFS_SHARED_SOURCES
        "${WIN32_PORT_DIR}/file_access_win32.cpp"
        "${WIN32_PORT_DIR}/file_io_win32.cpp"
        "${WIN32_PORT_DIR}/file_path_win32.cpp"
        "${WIN32_PORT_DIR}/file_traverser_win32.cpp"
        "${WIN32_PORT_DIR}/process_exec_win32.cpp"
        "${WIN32_PORT_DIR}/process_priority_win32.cpp"
        "${WIN32_PORT_DIR}/recycler_win32.cpp"
        "${WIN32_PORT_DIR}/resolve_path_win32.cpp"
        "${WIN32_PORT_DIR}/shutdown_win32.cpp"
        "${WIN32_PORT_DIR}/sys_error_win32.cpp"
        "${WIN32_PORT_DIR}/sys_info_win32.cpp"
        "${WIN32_PORT_DIR}/sys_version_win32.cpp"
        "${WIN32_PORT_DIR}/thread_win32.cpp"
        "${WIN32_PORT_DIR}/zstring_win32.cpp"
        "${WIN32_PORT_DIR}/darkmode_win32.cpp"
        "${WIN32_PORT_DIR}/icon_loader_win32.cpp"
        "${FFS_ROOT}/ext/win32/win32_hal.cpp"
        "${FFS_ROOT}/ext/win32/vss_snapshot.cpp"
        "${FFS_ROOT}/ext/win32/ffs_win32.rc"
    )
    set(DIR_WATCHER_SOURCE "${WIN32_PORT_DIR}/dir_watcher_win32.cpp")
else()
    list(APPEND FFS_SHARED_SOURCES
        "${CMAKE_CURRENT_SOURCE_DIR}/zen/file_access.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/zen/file_io.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/zen/file_path.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/zen/file_traverser.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/zen/process_exec.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/zen/process_priority.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/zen/recycler.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/zen/resolve_path.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/zen/shutdown.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/zen/sys_error.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/zen/sys_info.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/zen/sys_version.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/zen/thread.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/zen/zstring.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/wx+/darkmode.cpp"
        "${FFS_ROOT}/base/icon_loader.cpp"
    )
    set(DIR_WATCHER_SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/zen/dir_watcher.cpp")
endif()

set(FFS_SOURCES
    ${FFS_SHARED_SOURCES}
    "${CMAKE_CURRENT_SOURCE_DIR}/libcurl/curl_wrap.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/zen/http.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/zen/open_ssl.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/zen/zlib_wrap.cpp"
    "${FFS_ROOT}/application.cpp"
    "${FFS_ROOT}/base_tools.cpp"
    "${FFS_ROOT}/config.cpp"
    "${FFS_ROOT}/ffs_paths.cpp"
    "${FFS_ROOT}/icon_buffer.cpp"
    "${FFS_ROOT}/localization.cpp"
    "${FFS_ROOT}/log_file.cpp"
    "${FFS_ROOT}/status_handler.cpp"
    "${FFS_ROOT}/ext/fast_copy.cpp"
    "${FFS_ROOT}/ext/parallel_native_scan.cpp"
    "${FFS_ROOT}/base/algorithm.cpp"
    "${FFS_ROOT}/base/binary.cpp"
    "${FFS_ROOT}/base/comparison.cpp"
    "${FFS_ROOT}/base/db_file.cpp"
    "${FFS_ROOT}/base/dir_lock.cpp"
    "${FFS_ROOT}/base/file_hierarchy.cpp"
    "${FFS_ROOT}/base/multi_rename.cpp"
    "${FFS_ROOT}/base/parallel_scan.cpp"
    "${FFS_ROOT}/base/path_filter.cpp"
    "${FFS_ROOT}/base/speed_test.cpp"
    "${FFS_ROOT}/base/structures.cpp"
    "${FFS_ROOT}/base/synchronization.cpp"
    "${FFS_ROOT}/base/versioning.cpp"
    "${FFS_ROOT}/afs/abstract.cpp"
    "${FFS_ROOT}/afs/concrete.cpp"
    "${FFS_ROOT}/afs/ftp.cpp"
    "${FFS_ROOT}/afs/gdrive.cpp"
    "${FFS_ROOT}/afs/init_curl_libssh2.cpp"
    "${FFS_ROOT}/afs/native.cpp"
    "${FFS_ROOT}/afs/sftp.cpp"
    "${FFS_ROOT}/ui/abstract_folder_picker.cpp"
    "${FFS_ROOT}/ui/batch_config.cpp"
    "${FFS_ROOT}/ui/batch_status_handler.cpp"
    "${FFS_ROOT}/ui/cfg_grid.cpp"
    "${FFS_ROOT}/ui/command_box.cpp"
    "${FFS_ROOT}/ui/file_grid.cpp"
    "${FFS_ROOT}/ui/file_view.cpp"
    "${FFS_ROOT}/ui/folder_history_box.cpp"
    "${FFS_ROOT}/ui/folder_selector.cpp"
    "${FFS_ROOT}/ui/gui_generated.cpp"
    "${FFS_ROOT}/ui/gui_status_handler.cpp"
    "${FFS_ROOT}/ui/log_panel.cpp"
    "${FFS_ROOT}/ui/main_dlg.cpp"
    "${FFS_ROOT}/ui/progress_indicator.cpp"
    "${FFS_ROOT}/ui/rename_dlg.cpp"
    "${FFS_ROOT}/ui/search_grid.cpp"
    "${FFS_ROOT}/ui/small_dlgs.cpp"
    "${FFS_ROOT}/ui/sync_cfg.cpp"
    "${FFS_ROOT}/ui/tray_icon.cpp"
    "${FFS_ROOT}/ui/tree_grid.cpp"
    "${FFS_ROOT}/ui/triple_splitter.cpp"
    "${FFS_ROOT}/ui/version_check.cpp"
)

add_executable(FreeFileSync ${FFS_SOURCES})
target_include_directories(FreeFileSync PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${CMAKE_CURRENT_SOURCE_DIR}/zenXml"
    "${FFS_ROOT}"
)
target_link_libraries(FreeFileSync PRIVATE
    Threads::Threads
    ${WX_LIBRARIES}
    PkgConfig::OPENSSL
    PkgConfig::CURL
    PkgConfig::IDN2
    PkgConfig::SSH2
    PkgConfig::ZLIB
)

set(RTS_SOURCES
    ${FFS_SHARED_SOURCES}
    "${DIR_WATCHER_SOURCE}"
    "${FFS_ROOT}/RealTimeSync/application.cpp"
    "${FFS_ROOT}/RealTimeSync/config.cpp"
    "${FFS_ROOT}/RealTimeSync/folder_selector2.cpp"
    "${FFS_ROOT}/RealTimeSync/gui_generated.cpp"
    "${FFS_ROOT}/RealTimeSync/main_dlg.cpp"
    "${FFS_ROOT}/RealTimeSync/monitor.cpp"
    "${FFS_ROOT}/RealTimeSync/tray_menu.cpp"
    "${FFS_ROOT}/afs/abstract.cpp"
    "${FFS_ROOT}/ffs_paths.cpp"
    "${FFS_ROOT}/icon_buffer.cpp"
    "${FFS_ROOT}/localization.cpp"
)

add_executable(RealTimeSync ${RTS_SOURCES})
target_include_directories(RealTimeSync PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${CMAKE_CURRENT_SOURCE_DIR}/zenXml"
    "${FFS_ROOT}"
    "${FFS_ROOT}/RealTimeSync"
)
target_link_libraries(RealTimeSync PRIVATE
    Threads::Threads
    ${WX_LIBRARIES}
)

if(UNIX AND NOT APPLE)
    target_link_libraries(FreeFileSync PRIVATE PkgConfig::GTK3)
    target_link_libraries(RealTimeSync PRIVATE PkgConfig::GTK3)
    if(SELINUX_FOUND)
        target_compile_definitions(FreeFileSync PRIVATE HAVE_SELINUX)
        target_link_libraries(FreeFileSync PRIVATE PkgConfig::SELINUX)
    endif()
    target_link_options(FreeFileSync PRIVATE -Wl,-z,stack-size=16777216)
    target_link_options(RealTimeSync PRIVATE -Wl,-z,stack-size=16777216)
    set_target_properties(FreeFileSync RealTimeSync PROPERTIES
        BUILD_RPATH "\$ORIGIN/lib"
        INSTALL_RPATH "\$ORIGIN/lib"
    )
elseif(WIN32)
    target_sources(FreeFileSync PRIVATE "${FFS_ROOT}/ext/win32/resources/FreeFileSync.rc")
    target_sources(RealTimeSync PRIVATE "${FFS_ROOT}/ext/win32/resources/RealTimeSync.rc")
    set(WIN32_SYS_LIBS
        dwmapi ole32 oleaut32 wbemuuid shell32 comctl32 ws2_32
        normaliz powrprof bcrypt gdi32 user32 advapi32 shlwapi uuid
    )
    target_link_libraries(FreeFileSync PRIVATE ${WIN32_SYS_LIBS})
    target_link_libraries(RealTimeSync PRIVATE ${WIN32_SYS_LIBS})
    if(MINGW)
        target_link_options(FreeFileSync PRIVATE -Wl,--stack,16777216)
        target_link_options(RealTimeSync PRIVATE -Wl,--stack,16777216)
    endif()
    set_target_properties(FreeFileSync RealTimeSync PROPERTIES WIN32_EXECUTABLE TRUE)
endif()
