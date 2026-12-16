#pragma once

#include <cstdint>
#include <functional>
#include <zen/file_access.h>
#include <zen/zstring.h>

namespace ext
{
// High-performance 64-bit native file copy:
//   Linux:
//     1. Instant CoW reflink via ioctl(FICLONE) on Btrfs/XFS/bcachefs
//     2. Zero-copy in-kernel copy_file_range() in 8 MiB chunks (responsive progress & cancel)
//     3. Adaptive 2 MiB userspace read/write fallback with POSIX_FADV_DONTNEED for large files
//   Windows 64-bit:
//     Native CopyFileExW with \\?\ long-path support and progress callback
//
// Returns true if handled completely by fastCopyFile(), or false to fall back
// to standard zen::copyNewFile() if an unsupported edge case occurs.
bool tryFastCopyFile(const zen::Zstring& sourceFile,
                     const zen::Zstring& targetFile,
                     const zen::IoCallback& notifyUnbufferedIO,
                     zen::FileCopyResult& outResult);
} // namespace ext
