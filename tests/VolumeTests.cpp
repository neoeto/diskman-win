#include "core/VolumeInfo.h"
#include <cmath>
#include <iostream>
#include <set>

int main() {
    int failures = 0;
    auto expect = [&](bool check, const char* message) {
        if (!check) { ++failures; std::cerr << "FAIL: " << message << '\n'; }
    };
    diskman::VolumeInfo v;
    expect(v.usedBytes() == 0 && v.usageRatio() == 0.0, "inaccessible volume");
    v.accessible = true;
    v.totalBytes = 1024;
    v.freeBytes = 256;
    expect(v.usedBytes() == 768, "used capacity");
    expect(std::abs(v.usageRatio() - 0.75) < 0.0001, "usage ratio");
    v.freeBytes = 2048;
    expect(v.usedBytes() == 0, "clamp inconsistent free capacity");
    v.totalBytes = 0;
    expect(v.usageRatio() == 0.0, "zero capacity");
    expect(diskman::formatBytes(0) == L"0 B", "format zero");
    expect(diskman::formatBytes(1024) == L"1.0 KiB", "format KiB");
    expect(diskman::formatBytes(1073741824ULL) == L"1.0 GiB", "format GiB");
    auto volumes = diskman::enumerateLocalVolumes();
    std::set<std::wstring> roots;
    for (const auto& volume : volumes) {
        expect(volume.root.size() == 3, "drive root shape");
        expect(roots.insert(volume.root).second, "unique drive root");
        expect(volume.usageRatio() >= 0 && volume.usageRatio() <= 1, "bounded usage ratio");
    }
    expect(!volumes.empty(), "Windows has a local volume");
    return failures == 0 ? 0 : 1;
}
