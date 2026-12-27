#pragma once

#include <atomic>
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
    std::uint32_t nameOffset = 0;
    std::uint32_t nameLength = 0;
    NodeId parent = noNode;
    NodeId firstChild = noNode;
    NodeId nextSibling = noNode;
    bool directory = false;
};

struct ScanIssue {
    std::wstring path;
    std::uint32_t win32Error = 0;
};

struct ScanProgress {
    std::atomic<std::uint64_t> files{0}, directories{0}, bytes{0}, errors{0}, skipped{0};
};

struct ScanSnapshot {
    std::wstring root;
    std::wstring names;
    std::vector<ScanNode> nodes;
    std::vector<NodeId> largestFiles;
    std::vector<ScanIssue> issues; // Bounded diagnostic sample.
    std::uint64_t files = 0, directories = 0, errors = 0, skipped = 0, elapsedMs = 0;
    bool cancelled = false;
    bool rootFailed = false;

    [[nodiscard]] std::wstring_view name(NodeId id) const;
    [[nodiscard]] std::wstring path(NodeId id) const;
    [[nodiscard]] std::vector<NodeId> sortedChildren(NodeId parent) const;
};

// Read-only standard scan. Does not open file contents or follow reparse points.
[[nodiscard]] ScanSnapshot scanDirectory(const std::wstring& root,
    std::stop_token stop, ScanProgress& progress, unsigned workers = 4);
}
