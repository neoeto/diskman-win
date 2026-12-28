#pragma once
#include "core/DirectoryScanner.h"

namespace diskman {
enum class RecycleError { none, invalidPath, protectedPath, unsupportedVolume, unavailable, unsafeFile, changed, shellRefused, unconfirmed };
struct RecyclePreview {
    std::wstring root, path;
    FileIdentity identity, parentIdentity;
    std::uint64_t bytes = 0, allocation = 0, modifiedTicks = 0;
    std::int64_t created = 0, changed = 0;
    RecycleError error = RecycleError::invalidPath;
    [[nodiscard]] bool ready() const { return error == RecycleError::none; }
};
struct RecycleResult {
    RecycleError error = RecycleError::shellRefused;
    bool recycled = false;
    bool rescan = false; // Shell operation started; previous snapshot may be stale.
};
// Only ordinary files inside the scanned root; no directory recursion or permanent deletion.
[[nodiscard]] RecyclePreview prepareRecycle(const std::wstring& root,const std::wstring& path,
    std::uint64_t scannedBytes,std::uint64_t scannedModified);
[[nodiscard]] RecycleError validateRecycle(const RecyclePreview& preview);
[[nodiscard]] RecycleResult recycleFile(const RecyclePreview& preview,std::uintptr_t ownerWindow = 0);
[[nodiscard]] bool revealFile(const std::wstring& path);
}
