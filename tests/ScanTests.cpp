#include "core/DirectoryScanner.h"
#include <Windows.h>
#include <winioctl.h>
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
    // Pure identity test also runs when the environment disallows creating
    // real hard links. A matching ID on a different volume is not shared.
    diskman::ScanSnapshot synthetic;
    synthetic.root = L"C:\\fixture";
    synthetic.nodes.emplace_back();
    synthetic.nodes[0].directory = true;
    for (auto name : {L"z", L"a", L"m", L"other"}) {
        diskman::ScanNode node;
        node.bytes = 4096;
        node.allocatedBytes = 4096;
        node.nameOffset = static_cast<std::uint32_t>(synthetic.names.size());
        node.nameLength = static_cast<std::uint32_t>(std::wstring_view(name).size());
        node.parent = 0;
        synthetic.names += name;
        synthetic.nodes.push_back(node);
    }
    diskman::FileIdentity identity{42, {1}};
    diskman::FileIdentity otherVolume{43, {1}};
    std::vector<diskman::FileIdentityRecord> records{{identity, 3}, {otherVolume, 4}, {identity, 1}, {identity, 2}};
    diskman::deduplicateFileAllocations(synthetic, records);
    expect(synthetic.sharedLinks == 2 && synthetic.nodes[2].allocatedBytes == 4096 &&
        synthetic.nodes[1].sharedLink && synthetic.nodes[3].sharedLink &&
        synthetic.nodes[1].allocatedBytes == 0 && synthetic.nodes[3].allocatedBytes == 0 &&
        synthetic.nodes[1].bytes == 4096 && synthetic.nodes[4].allocatedBytes == 4096 &&
        !synthetic.nodes[4].sharedLink, "deterministic identity deduplication and volume isolation");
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
    expect(single.nodes[0].allocatedBytes == result.nodes[0].allocatedBytes, "allocation independent of thread count");
    auto legacy = diskman::scanDirectory(dir.wstring(), stop.get_token(), progress, 4, diskman::ScanMode::legacy);
    expect(legacy.files == result.files && legacy.nodes[0].bytes == expected, "legacy logical result matches");
    auto mftFallback=diskman::scanDirectory(dir.wstring(),stop.get_token(),progress,4,diskman::ScanMode::mftAssisted);
    expect(mftFallback.mftStatus==diskman::MftStatus::unsupportedScope&&mftFallback.mftRecords==0,"MFT folder fallback without volume access");
    expect(mftFallback.files==result.files&&mftFallback.directories==result.directories&&mftFallback.size(0)==result.size(0)&&
        mftFallback.size(0,true)==result.size(0,true)&&mftFallback.nodes[0].unknownAllocation==result.nodes[0].unknownAllocation,"MFT fallback preserves scanner results");
    for (diskman::NodeId id=1; id<result.nodes.size(); ++id) {
        if (result.nodes[id].directory) continue;
        expect(result.nodes[id].modifiedTicks != 0, "extended write time captured");
        bool sameTime=false;
        for (diskman::NodeId j=1; j<legacy.nodes.size(); ++j)
            if (legacy.path(j)==result.path(id)) { sameTime=legacy.nodes[j].modifiedTicks==result.nodes[id].modifiedTicks; break; }
        expect(sameTime, "legacy and extended timestamps agree");
    }
    expect(legacy.metadataDirectories == 0 && legacy.legacyDirectories > 0 &&
        legacy.nodes[0].unknownAllocation == legacy.files && legacy.nodes[0].allocatedBytes == 0,
        "legacy unknown allocation is tracked");
    wchar_t volumeRoot[MAX_PATH]{}, fsName[MAX_PATH]{};
    const bool ntfs = GetVolumePathNameW(dir.c_str(), volumeRoot, MAX_PATH) &&
        GetVolumeInformationW(volumeRoot, nullptr, 0, nullptr, nullptr, nullptr, fsName, MAX_PATH) &&
        std::wstring_view(fsName) == L"NTFS";
    if (ntfs) {
        expect(result.metadataDirectories > 0 && result.nodes[0].unknownAllocation == 0, "NTFS extended metadata available");
        std::uint64_t allocation = 0;
        for (const auto& item : fs::recursive_directory_iterator(dir)) {
            if (!item.is_regular_file()) continue;
            HANDLE handle = CreateFileW(item.path().c_str(), FILE_READ_ATTRIBUTES,
                FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
            FILE_STANDARD_INFO info{};
            const bool ok = handle != INVALID_HANDLE_VALUE &&
                GetFileInformationByHandleEx(handle, FileStandardInfo, &info, sizeof(info));
            expect(ok, "reference allocation query");
            if (ok) allocation += static_cast<std::uint64_t>(info.AllocationSize.QuadPart);
            if (handle != INVALID_HANDLE_VALUE) CloseHandle(handle);
        }
        expect(result.nodes[0].allocatedBytes == allocation, "batch allocation agrees with reference");
        const auto link = dir / L"hardlink.bin";
        std::error_code hardLinkError;
        fs::create_hard_link(dir / L"nested" / L"large.bin", link, hardLinkError);
        if (!hardLinkError) {
            auto linked = diskman::scanDirectory(dir.wstring(), stop.get_token(), progress, 4);
            expect(linked.files == result.files + 1 && linked.nodes[0].bytes == expected + 4096, "hard link counted logically");
            expect(linked.sharedLinks == 1 && linked.nodes[0].allocatedBytes == allocation, "hard link allocated once");
            auto serial = diskman::scanDirectory(dir.wstring(), stop.get_token(), progress, 1);
            for (auto& node : linked.nodes) if (node.sharedLink) {
                auto id = static_cast<diskman::NodeId>(&node - linked.nodes.data());
                bool found = false;
                for (diskman::NodeId j = 0; j < serial.nodes.size(); ++j)
                    if (serial.path(j) == linked.path(id)) found = serial.nodes[j].sharedLink;
                expect(found, "stable hard link attribution");
            }
            fs::remove(link);
        } else {
            std::cout << "SKIP: hard links unavailable\n";
        }
        const auto sparse = dir / L"sparse.bin";
        HANDLE handle = CreateFileW(sparse.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (handle != INVALID_HANDLE_VALUE) {
            DWORD returned = 0;
            LARGE_INTEGER end{}; end.QuadPart = 64ULL * 1024 * 1024;
            const bool marked = DeviceIoControl(handle, FSCTL_SET_SPARSE, nullptr, 0, nullptr, 0, &returned, nullptr) &&
                SetFilePointerEx(handle, end, nullptr, FILE_BEGIN) && SetEndOfFile(handle);
            CloseHandle(handle);
            if (marked) {
                auto sparseResult = diskman::scanDirectory(dir.wstring(), stop.get_token(), progress);
                expect(sparseResult.nodes[0].bytes == expected + 64ULL * 1024 * 1024, "sparse logical length");
                expect(sparseResult.nodes[0].allocatedBytes < sparseResult.nodes[0].bytes, "sparse allocation below logical length");
            } else std::cout << "SKIP: sparse file creation unsupported\n";
            fs::remove(sparse);
        }
        std::cout << "NTFS metadata directories: " << result.metadataDirectories << ", allocation: "
                  << result.nodes[0].allocatedBytes << " bytes\n";
    }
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
