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

std::vector<NodeId> ScanSnapshot::sortedChildren(NodeId parent) const {
    std::vector<NodeId> ids;
    if (parent >= nodes.size()) return ids;
    for (NodeId child = nodes[parent].firstChild; child != noNode; child = nodes[child].nextSibling)
        ids.push_back(child);
    std::sort(ids.begin(), ids.end(), [&](NodeId a, NodeId b) {
        if (nodes[a].bytes != nodes[b].bytes) return nodes[a].bytes > nodes[b].bytes;
        if (nodes[a].directory != nodes[b].directory) return nodes[a].directory;
        return name(a) < name(b);
    });
    return ids;
}
}
