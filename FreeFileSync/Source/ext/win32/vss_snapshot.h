#pragma once

#ifdef _WIN32
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <zen/file_access.h>
#include <zen/zstring.h>

namespace ext::win32
{
// Thread-safe Windows Volume Shadow Copy Service (VSS) manager for copying
// locked files (ERROR_SHARING_VIOLATION / ERROR_LOCK_VIOLATION).
//
// Design:
//   - Zero overhead on normal unlocked files (lazy on-demand activation).
//   - Uses standard WMI COM (Win32_ShadowCopy::Create via wbemidl.h) so it
//     compiles cleanly with MSYS2 MinGW-w64 UCRT64 without MSVC-only VSS SDK headers.
//   - Caches one shadow snapshot per drive volume (e.g., "C:\\") across all
//     parallel sync threads and cleans up all snapshots on process exit.
class VssSnapshotManager
{
public:
    static VssSnapshotManager& instance();

    // Returns true if the current process has elevated Administrator privileges
    // required by Windows VSS to create volume shadow copies.
    static bool isProcessElevated();

    // Resolves a local drive path (e.g., "C:\\Users\\...\\NTUSER.DAT") to its
    // shadow-copy device path (e.g., "\\\\?\\GLOBALROOT\\Device\\HarddiskVolumeShadowCopyN\\Users\\...\\NTUSER.DAT").
    // Returns std::nullopt if VSS creation is unavailable or fails.
    std::optional<std::wstring> resolveShadowPath(const std::wstring& win32Path);

    // Releases all shadow copies created during this session.
    void releaseAllSnapshots();

private:
    VssSnapshotManager() = default;
    ~VssSnapshotManager();

    VssSnapshotManager(const VssSnapshotManager&) = delete;
    VssSnapshotManager& operator=(const VssSnapshotManager&) = delete;

    struct SnapshotEntry
    {
        std::wstring shadowId;     // e.g. "{GUID}"
        std::wstring deviceObject; // e.g. "\\\\?\\GLOBALROOT\\Device\\HarddiskVolumeShadowCopy1"
    };

    std::optional<SnapshotEntry> createVolumeSnapshot(const std::wstring& volumeRoot);
    void deleteVolumeSnapshot(const std::wstring& shadowId);

    std::mutex mtx_;
    std::unordered_map<std::wstring, SnapshotEntry> volumeCache_;
    std::unordered_map<std::wstring, std::shared_ptr<std::mutex>> volumeCreateMtx_;
};
} // namespace ext::win32
#endif
