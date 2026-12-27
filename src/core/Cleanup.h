#pragma once
#include "core/DirectoryScanner.h"
#include <atomic>
#include <cstdint>
#include <stop_token>
#include <string>
#include <vector>

namespace diskman {
enum class CleanupMatch { temporaryExtension, cacheFile };
enum class CleanupRisk { cautious, applicationCache };
struct CleanupRule {
    std::string id;
    std::wstring name;
    std::wstring description;
    std::wstring root; // Fixed application-owned scope, not arbitrary user input.
    CleanupMatch match = CleanupMatch::temporaryExtension;
    CleanupRisk risk = CleanupRisk::cautious;
    unsigned minAgeDays = 14;
};
struct CleanupCandidate {
    std::wstring relativePath;
    std::wstring canonicalPath;
    FileIdentity identity;
    std::uint64_t logicalBytes = 0, allocatedBytes = 0;
    std::int64_t created = 0, written = 0, changed = 0;
};
struct CleanupGroup {
    CleanupRule rule;
    FileIdentity rootIdentity;
    std::wstring canonicalRoot;
    std::vector<CleanupCandidate> files;
    std::uint64_t logicalBytes = 0, allocatedBytes = 0, skipped = 0, errors = 0;
    bool available = false, limited = false;
};
struct CleanupPlan {
    std::vector<CleanupGroup> groups;
    bool cancelled = false;
};
struct CleanupProgress {
    std::atomic<std::uint64_t> inspected{0}, candidates{0}, allocatedBytes{0}, processed{0};
};
struct CleanupReport {
    std::uint64_t selected = 0, removed = 0, removedAllocation = 0, skipped = 0;
    bool cancelled = false;
    std::vector<std::wstring> notes;
};

// Built-in allowlist scoped to the current user's LocalAppData.
// Callers should not construct production rules from user-entered paths.
[[nodiscard]] std::vector<CleanupRule> defaultCleanupRules();
[[nodiscard]] CleanupPlan scanCleanup(const std::vector<CleanupRule>& rules,
    std::stop_token stop, CleanupProgress& progress);
// Only entries in the reviewed plan are eligible; every entry is revalidated.
[[nodiscard]] CleanupReport executeCleanup(const CleanupPlan& plan,
    const std::vector<bool>& selected, std::stop_token stop, CleanupProgress& progress);
}
