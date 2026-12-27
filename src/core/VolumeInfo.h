#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace diskman {

enum class DriveKind { fixed, removable, optical, ramdisk, unknown };

struct VolumeInfo {
    std::wstring root;
    std::wstring label;
    std::wstring fileSystem;
    DriveKind kind = DriveKind::unknown;
    bool accessible = false;
    std::uint64_t totalBytes = 0;
    std::uint64_t freeBytes = 0;
    // totalBytes and freeBytes use the same caller-visible quota scope.
    std::uint64_t volumeFreeBytes = 0;
    std::uint32_t errorCode = 0;
    std::uint32_t metadataErrorCode = 0;

    [[nodiscard]] std::uint64_t usedBytes() const noexcept;
    [[nodiscard]] double usageRatio() const noexcept;
};

[[nodiscard]] std::vector<VolumeInfo> enumerateLocalVolumes();
[[nodiscard]] std::wstring formatBytes(std::uint64_t bytes);

} // namespace diskman
