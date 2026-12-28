#include "core/FileAnalysis.h"
#include <Windows.h>
#include <algorithm>
#include <climits>
#include <numeric>
#include <queue>
#include <stdexcept>

namespace diskman {
namespace {
// Extensions are ASCII; avoid per-file allocations and locale-sensitive folding.
wchar_t asciiLower(wchar_t c) { return c >= L'A' && c <= L'Z' ? c + (L'a' - L'A') : c; }
bool extensionIn(std::wstring_view ext, std::wstring_view options) {
    for (std::size_t pos = 0; pos < options.size();) {
        const auto end = options.find(L' ', pos);
        const auto e = options.substr(pos, end == std::wstring_view::npos ? end : end - pos);
        if (ext.size() == e.size() && std::equal(ext.begin(), ext.end(), e.begin(),
            [](wchar_t a, wchar_t b) { return asciiLower(a) == b; })) return true;
        if (end == std::wstring_view::npos) break;
        pos = end + 1;
    }
    return false;
}
bool containsOrdinal(std::wstring_view text, std::wstring_view query) {
    if (query.empty()) return true;
    if (query.size() > text.size() || query.size() > INT_MAX) return false;
    for (std::size_t i = 0; i <= text.size() - query.size(); ++i) {
        if (CompareStringOrdinal(text.data() + i, static_cast<int>(query.size()), query.data(),
                                 static_cast<int>(query.size()), TRUE) == CSTR_EQUAL) return true;
    }
    return false;
}
void add(FileCategoryStats& stats, const ScanNode& node) {
    ++stats.count; stats.logicalBytes += node.bytes; stats.allocatedBytes += node.allocatedBytes;
    stats.unknownAllocation += node.unknownAllocation;
}
}
FileCategory classifyFile(std::wstring_view name) noexcept {
    const auto dot = name.rfind(L'.');
    if (dot == std::wstring_view::npos || dot == 0 || dot + 1 == name.size()) return FileCategory::other;
    const auto ext = name.substr(dot + 1);
    if (extensionIn(ext,L"mp4 mkv avi mov wmv m4v webm flv mpeg mpg ts m2ts")) return FileCategory::video;
    if (extensionIn(ext,L"jpg jpeg png gif webp bmp tiff tif svg heic heif raw ico dng psd avif")) return FileCategory::image;
    if (extensionIn(ext,L"mp3 wav flac aac m4a ogg opus wma aiff")) return FileCategory::audio;
    if (extensionIn(ext,L"txt pdf doc docx xls xlsx ppt pptx csv rtf odt ods odp epub md")) return FileCategory::document;
    if (extensionIn(ext,L"zip rar 7z gz tar bz2 xz zst tgz cab")) return FileCategory::archive;
    if (extensionIn(ext,L"exe dll msi msix appx sys ocx com msp")) return FileCategory::program;
    if (extensionIn(ext,L"iso img vhd vhdx vmdk qcow qcow2 wim esd")) return FileCategory::diskImage;
    if (extensionIn(ext,L"cpp c h hpp cs py js tsx jsx java go rs qml json xml html css sql yaml yml cmake")) return FileCategory::source;
    return FileCategory::other;
}
FileQueryResult queryFiles(const ScanSnapshot& snapshot, const FileQuery& query, std::stop_token stop) {
    FileQueryResult result;
    if (query.category < -1 || query.category >= static_cast<int>(categoryCount)) throw std::invalid_argument("Invalid category");
    for (std::size_t i = 1; i < snapshot.nodes.size(); ++i) {
        if (stop.stop_requested()) { result.cancelled = true; return result; }
        const auto id = static_cast<NodeId>(i);
        const auto& node = snapshot.nodes[id];
        if (node.directory || snapshot.size(id,query.allocated) < query.minimumBytes) continue;
        // Unknown allocations are not treated as zero when a positive minimum is selected.
        if (query.allocated && query.minimumBytes > 0 && node.unknownAllocation) continue;
        if (query.modifiedBefore && (!node.modifiedTicks || node.modifiedTicks >= query.modifiedBefore)) continue;
        const auto name = snapshot.name(id);
        if (!query.text.empty() && !containsOrdinal(name,query.text)) {
            if (!query.searchPath || !containsOrdinal(snapshot.path(id),query.text)) continue;
        }
        const auto category = static_cast<int>(classifyFile(name));
        add(result.categories[category],node);
        if (query.category != -1 && query.category != category) continue;
        result.rows.push_back(id); add(result.matched,node);
    }
    // Cancellation during sorting cannot leave a partially exposed result.
    struct Cancelled {};
    std::size_t comparisons = 0;
    try {
        std::sort(result.rows.begin(),result.rows.end(),[&](NodeId a,NodeId b){
            if ((++comparisons & 4095) == 0 && stop.stop_requested()) throw Cancelled{};
            const auto& x=snapshot.nodes[a]; const auto& y=snapshot.nodes[b];
            if (query.sort == FileSort::sizeDescending || query.sort == FileSort::sizeAscending) {
                if (query.allocated && bool(x.unknownAllocation) != bool(y.unknownAllocation)) return !x.unknownAllocation;
                auto s=snapshot.size(a,query.allocated), t=snapshot.size(b,query.allocated);
                if(s!=t) return query.sort==FileSort::sizeDescending?s>t:s<t;
            } else if(query.sort==FileSort::modifiedNewest || query.sort==FileSort::modifiedOldest) {
                if(bool(x.modifiedTicks)!=bool(y.modifiedTicks)) return x.modifiedTicks!=0;
                if(x.modifiedTicks!=y.modifiedTicks) return query.sort==FileSort::modifiedNewest?x.modifiedTicks>y.modifiedTicks:x.modifiedTicks<y.modifiedTicks;
            } else if(query.sort==FileSort::nameAscending) {
                const auto n=snapshot.name(a),m=snapshot.name(b);
                const auto comparison=CompareStringOrdinal(n.data(),static_cast<int>(n.size()),m.data(),static_cast<int>(m.size()),TRUE);
                if(comparison==CSTR_LESS_THAN || comparison==CSTR_GREATER_THAN) return comparison==CSTR_LESS_THAN;
            }
            return a<b;
        });
    } catch(const Cancelled&) {result.cancelled=true; return result;}
    // Independent top-size selection means chart geometry never changes because of list sort.
    auto larger = [&](std::size_t a,std::size_t b) { auto x=snapshot.size(result.rows[a],query.allocated),y=snapshot.size(result.rows[b],query.allocated); return x!=y?x>y:result.rows[a]<result.rows[b]; };
    std::priority_queue<std::size_t,std::vector<std::size_t>,decltype(larger)> top(larger);
    for(std::size_t row=0;row<result.rows.size();++row) {
        if(stop.stop_requested()) {result.cancelled=true;return result;}
        if(!snapshot.size(result.rows[row],query.allocated)) continue;
        if(top.size()<24) top.push(row);
        else if(larger(row,top.top())) {top.pop();top.push(row);}
    }
    while(!top.empty()) {result.chartRows.push_back(top.top());top.pop();}
    std::reverse(result.chartRows.begin(),result.chartRows.end());
    return result;
}
}
