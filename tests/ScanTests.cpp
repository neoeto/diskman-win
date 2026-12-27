#include "core/DirectoryScanner.h"
#include <Windows.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>

namespace fs = std::filesystem;
int main() {
    // A unique test-owned directory; never scan or delete outside this fixture.
    const auto dir = fs::temp_directory_path() / (L"DiskManScanTest-" +
        std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount64()));
    struct Fixture {
        fs::path path;
        ~Fixture() { std::error_code error; fs::remove_all(path, error); }
    };
    if (!fs::create_directory(dir)) throw std::runtime_error("Fixture creation failed");
    const Fixture fixture{dir};
    fs::create_directories(dir / L"nested" / L"deep");
    auto write = [](const fs::path& path, std::size_t bytes) {
        std::ofstream file(path, std::ios::binary);
        file << std::string(bytes, 'x');
        if (!file) throw std::runtime_error("fixture write failed");
    };
    write(dir / L"small.txt", 10);
    write(dir / L"nested" / L"large.bin", 4096);
    write(dir / L"nested" / L"deep" / L"empty.txt", 0);
    write(dir / L"\u4e2d\u6587.txt", 99);
    // Add many sibling directories to exercise queue concurrency.
    for (int i = 0; i < 32; ++i) {
        auto child = dir / (L"batch-" + std::to_wstring(i));
        fs::create_directory(child);
        write(child / L"data.bin", 32);
    }
    int failures = 0;
    auto expect = [&](bool ok, const char* message) {
        if (!ok) { ++failures; std::cerr << "FAIL: " << message << '\n'; }
    };
    std::stop_source stop;
    diskman::ScanProgress progress;
    auto result = diskman::scanDirectory(dir.wstring(), stop.get_token(), progress, 4);
    const std::uint64_t expected = 10 + 4096 + 99 + 32 * 32;
    expect(!result.cancelled && !result.rootFailed && result.errors == 0, "successful scan");
    expect(result.files == 36, "file count");
    expect(result.directories == 35, "directory count including root");
    expect(!result.nodes.empty() && result.nodes[0].bytes == expected, "recursive byte aggregation");
    expect(progress.bytes == expected, "progress bytes");
    auto children = result.sortedChildren(0);
    expect(!children.empty() && result.name(children[0]) == L"nested", "descending child order");
    expect(!result.largestFiles.empty() && result.name(result.largestFiles[0]) == L"large.bin", "largest file");
    if (!result.largestFiles.empty())
        expect(result.path(result.largestFiles[0]) == (dir / L"nested" / L"large.bin").wstring(), "path reconstruction");
    auto single = diskman::scanDirectory(dir.wstring(), stop.get_token(), progress, 1);
    expect(single.files == result.files && single.nodes[0].bytes == expected, "single/multi worker match");
    auto missing = diskman::scanDirectory((dir / L"missing").wstring(), stop.get_token(), progress);
    expect(missing.rootFailed && missing.errors == 1, "missing directory");
    stop.request_stop();
    auto cancelled = diskman::scanDirectory(dir.wstring(), stop.get_token(), progress);
    expect(cancelled.cancelled && cancelled.files == 0, "pre-cancelled scan");
    // Symbolic links require Developer Mode or permission, so this case is conditional.
    std::error_code ec;
    fs::create_directory_symlink(dir / L"nested", dir / L"link", ec);
    if (!ec) {
        std::stop_source fresh;
        auto linked = diskman::scanDirectory(dir.wstring(), fresh.get_token(), progress);
        expect(linked.skipped >= 1 && linked.nodes[0].bytes == expected, "reparse directory skipped");
    } else {
        std::cout << "SKIP: symlink fixture not permitted\n";
    }
    std::cout << "Scan fixture: " << result.files << " files, " << result.directories
              << " directories, " << result.nodes[0].bytes << " bytes in " << result.elapsedMs << " ms\n";
    return failures ? 1 : 0;
}
