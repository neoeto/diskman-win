#pragma once

#include <atomic>
#include <array>
#include <compare>
#include <cstdint>
#include <limits>
#include <stop_token>
#include <string>
#include <string_view>
#include <vector>

namespace diskman {
using NodeId = std::uint32_t;
inline constexpr NodeId noNode = std::numeric_limits<NodeId>::max();

struct ScanNode {
    std::uint64_t bytes = 0;  // Logical size, counted per directory entry.
    std::uint64_t allocatedBytes = 0; // Known allocation attributed once per file identity.
    std::uint64_t modifiedTicks = 0; // Windows FILETIME (UTC), zero if unavailable.
    std::uint32_t nameOffset = 0;
    std::uint32_t nameLength = 0;
    NodeId parent = noNode;
    NodeId firstChild = noNode;
    NodeId nextSibling = noNode;
    bool directory = false;
    bool sharedLink = false; // Another observed pathname owns the allocation.
    std::uint32_t unknownAllocation = 0; // Number of entries with unknown allocation.
};

enum class ScanMode { automatic, legacy, mftAssisted };
enum class MftStatus { notRequested, indexing, ready, unsupportedScope, unsupportedVolume, accessDenied, ioError, invalidData, limitReached, cancelled };
[[nodiscard]] const char* mftStatusName(MftStatus status) noexcept;

struct FileIdentity {
    std::uint64_t volume = 0;
    std::array<unsigned char, 16> file{};
    auto operator<=>(const FileIdentity&) const = default;
};
struct FileIdentityRecord { FileIdentity identity; NodeId id; };

struct ScanIssue {
    std::wstring path;
    std::uint32_t win32Error = 0;
};

struct ScanProgress {
    std::atomic<std::uint64_t> files{0}, directories{0}, bytes{0}, errors{0}, skipped{0};
    std::atomic<std::uint64_t> metadataDirectories{0}, legacyDirectories{0};
    std::atomic<MftStatus> mftStatus{MftStatus::notRequested};
    std::atomic<std::uint64_t> mftRecords{0}, mftDirectories{0}, mftHints{0}, mftElapsedMs{0};
    std::atomic<std::uint32_t> mftError{0};
};

struct ScanSnapshot {
    std::wstring root;
    std::wstring names;
    std::vector<ScanNode> nodes;
    std::vector<NodeId> largestFiles;
    std::vector<NodeId> largestAllocatedFiles;
    std::vector<ScanIssue> issues; // Bounded diagnostic sample.
    std::uint64_t files = 0, directories = 0, errors = 0, skipped = 0, elapsedMs = 0;
    std::uint64_t metadataDirectories = 0, legacyDirectories = 0, sharedLinks = 0;
    MftStatus mftStatus = MftStatus::notRequested;
    std::uint64_t mftRecords = 0, mftDirectories = 0, mftHints = 0, mftElapsedMs = 0;
    std::uint32_t mftError = 0;
    bool cancelled = false;
    bool rootFailed = false;

    [[nodiscard]] std::wstring_view name(NodeId id) const;
    [[nodiscard]] std::wstring path(NodeId id) const;
    [[nodiscard]] std::uint64_t size(NodeId id, bool allocated = false) const noexcept;
    [[nodiscard]] std::vector<NodeId> sortedChildren(NodeId parent, bool allocated = false) const;
};

// Called before directory aggregation; identities are collected only for files
// with known allocation. Sorting uses a temporary compact sidecar.
void deduplicateFileAllocations(ScanSnapshot& snapshot, std::vector<FileIdentityRecord>& identities);

// Read-only standard scan. Does not open file contents or follow reparse points.
[[nodiscard]] ScanSnapshot scanDirectory(const std::wstring& root,
    std::stop_token stop, ScanProgress& progress, unsigned workers = 4,
    ScanMode mode = ScanMode::automatic);
}
