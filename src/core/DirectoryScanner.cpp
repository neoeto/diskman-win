#include "core/DirectoryScanner.h"
#include <algorithm>

namespace diskman {
std::wstring_view ScanSnapshot::name(NodeId id) const {
    if (id >= nodes.size()) return {};
    const auto& n = nodes[id];
    return std::wstring_view(names).substr(n.nameOffset, n.nameLength);
}

std::wstring ScanSnapshot::path(NodeId id) const {
    if (id >= nodes.size()) return {};
    std::vector<NodeId> parents;
    while (id != 0 && id != noNode) {
        parents.push_back(id);
        id = nodes[id].parent;
    }
    auto result = root;
    for (auto it = parents.rbegin(); it != parents.rend(); ++it) {
        if (!result.empty() && result.back() != L'\\') result += L'\\';
        result.append(name(*it));
    }
    return result;
}

std::uint64_t ScanSnapshot::size(NodeId id, bool allocated) const noexcept {
    if (id >= nodes.size()) return 0;
    return allocated ? nodes[id].allocatedBytes : nodes[id].bytes;
}

std::vector<NodeId> ScanSnapshot::sortedChildren(NodeId parent, bool allocated) const {
    std::vector<NodeId> ids;
    if (parent >= nodes.size()) return ids;
    for (NodeId child = nodes[parent].firstChild; child != noNode; child = nodes[child].nextSibling)
        ids.push_back(child);
    std::sort(ids.begin(), ids.end(), [&](NodeId a, NodeId b) {
        if (size(a, allocated) != size(b, allocated)) return size(a, allocated) > size(b, allocated);
        if (nodes[a].directory != nodes[b].directory) return nodes[a].directory;
        return name(a) < name(b);
    });
    return ids;
}

void deduplicateFileAllocations(ScanSnapshot& snapshot, std::vector<FileIdentityRecord>& identities) {
    std::sort(identities.begin(), identities.end(), [](const auto& a, const auto& b) {
        return a.identity < b.identity;
    });
    for (std::size_t first = 0; first < identities.size();) {
        auto end = first + 1;
        while (end < identities.size() && identities[end].identity == identities[first].identity) ++end;
        if (end - first > 1) {
            NodeId owner = identities[first].id;
            auto ownerPath = snapshot.path(owner);
            for (auto i = first + 1; i < end; ++i) {
                auto candidate = snapshot.path(identities[i].id);
                if (candidate < ownerPath) { owner = identities[i].id; ownerPath = std::move(candidate); }
            }
            for (auto i = first; i < end; ++i) {
                const auto id = identities[i].id;
                if (id == owner) continue;
                snapshot.nodes[id].allocatedBytes = 0;
                snapshot.nodes[id].sharedLink = true;
                ++snapshot.sharedLinks;
            }
        }
        first = end;
    }
}
}
