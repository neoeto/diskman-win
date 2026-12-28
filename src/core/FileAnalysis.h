#pragma once
#include "core/DirectoryScanner.h"
#include <array>

namespace diskman {
enum class FileCategory { video, image, audio, document, archive, program, diskImage, source, other, count };
inline constexpr auto categoryCount = static_cast<std::size_t>(FileCategory::count);
enum class FileSort { sizeDescending, sizeAscending, nameAscending, modifiedNewest, modifiedOldest };

struct FileQuery {
    std::wstring text;
    bool searchPath = false;
    int category = -1; // -1 = all categories
    std::uint64_t minimumBytes = 0;
    std::uint64_t modifiedBefore = 0; // UTC FILETIME, 0 = no age constraint
    bool allocated = false;
    FileSort sort = FileSort::sizeDescending;
};
struct FileCategoryStats {
    std::uint64_t count = 0, logicalBytes = 0, allocatedBytes = 0, unknownAllocation = 0;
};
struct FileQueryResult {
    std::vector<NodeId> rows;
    std::vector<std::size_t> chartRows; // row indices of largest 24 positive-size matches
    std::array<FileCategoryStats, categoryCount> categories{}; // before category restriction
    FileCategoryStats matched;
    bool cancelled = false;
};
[[nodiscard]] FileCategory classifyFile(std::wstring_view name) noexcept;
[[nodiscard]] FileQueryResult queryFiles(const ScanSnapshot& snapshot, const FileQuery& query,
                                       std::stop_token stop = {});
}
