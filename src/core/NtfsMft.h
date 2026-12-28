#pragma once
#include "core/DirectoryScanner.h"
#include <cstddef>
#include <span>

namespace diskman {
// Bounded, filename-free directory index. MFT metadata is only a scheduling
// hint; never creates a visible ScanNode or supplies file sizes on its own.
inline constexpr std::uint64_t mftUnknownOrder=std::numeric_limits<std::uint64_t>::max();
inline constexpr std::size_t mftRecordLimit=20'000'000, mftDirectoryLimit=2'000'000;
struct MftIndex {
    MftStatus status=MftStatus::notRequested;
    std::uint64_t records=0, next=0, volumeSerial=0, elapsedMs=0;
    std::uint32_t error=0;
    std::vector<std::uint64_t> directories;
    [[nodiscard]] std::uint64_t order(std::uint64_t serial,const unsigned char* identifier) const noexcept;
};
// Parses the FSCTL_ENUM_USN_DATA result: 8-byte continuation cursor followed
// by USN_RECORD_V2 records. No filenames are retained or exposed.
[[nodiscard]] MftStatus appendMftPage(std::span<const std::byte> data,MftIndex& index);
void finishMftIndex(MftIndex& index);
[[nodiscard]] MftIndex readMftIndex(const std::wstring& root,std::stop_token stop,ScanProgress& progress);
}
