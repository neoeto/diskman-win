#include "core/VolumeInfo.h"
#include "core/DirectoryScanner.h"
#include <Windows.h>
#include <shellapi.h>
#include <iostream>
#include <string>
#include <exception>

namespace {
std::string utf8(const std::wstring& value) {
    if (value.empty()) return {};
    auto size = WideCharToMultiByte(CP_UTF8, 0, value.data(), static_cast<int>(value.size()), nullptr, 0, nullptr, nullptr);
    if (size <= 0) return {};
    std::string result(static_cast<size_t>(size), '\0');
    WideCharToMultiByte(CP_UTF8, 0, value.data(), static_cast<int>(value.size()), result.data(), size, nullptr, nullptr);
    return result;
}
}
int main() {
    SetConsoleOutputCP(CP_UTF8);
    try {
        int argc = 0;
        auto argv = CommandLineToArgvW(GetCommandLineW(), &argc);
        if (!argv) throw std::runtime_error("Cannot read command line");
        std::vector<std::wstring> args(argv, argv + argc);
        LocalFree(argv);
        if (args.size() > 1 && args[1] == L"--scan") {
            if (args.size() < 3 || args.size() > 4 || (args.size() == 4 && args[3] != L"--legacy" && args[3] != L"--mft")) {
                std::cerr << "Usage: diskman-cli --scan <directory> [--legacy|--mft]\n";
                return 2;
            }
            diskman::ScanProgress progress;
            std::stop_source stop;
            const auto mode = args.size() == 4 ? (args[3] == L"--legacy" ? diskman::ScanMode::legacy : diskman::ScanMode::mftAssisted) : diskman::ScanMode::automatic;
            auto snapshot = diskman::scanDirectory(args[2], stop.get_token(), progress, 4, mode);
            const auto unknown = snapshot.nodes.empty() ? 0 : snapshot.nodes[0].unknownAllocation;
            std::cout << "Root: " << utf8(snapshot.root) << "\nFiles: " << snapshot.files
                      << "\nDirectories: " << snapshot.directories << "\nLogical bytes: " << snapshot.size(0)
                      << "\nKnown allocated bytes: " << snapshot.size(0, true) << "\nUnknown file allocations: " << unknown
                      << "\nShared links: " << snapshot.sharedLinks << "\nExtended directories: " << snapshot.metadataDirectories
                      << "\nFallback directories: " << snapshot.legacyDirectories << "\nErrors: " << snapshot.errors
                      << "\nSkipped: " << snapshot.skipped << "\nElapsed ms: " << snapshot.elapsedMs << '\n';
            if(mode==diskman::ScanMode::mftAssisted){
                std::cout<<"MFT index: "<<diskman::mftStatusName(snapshot.mftStatus)
                    <<"\nMFT records (not file count): "<<snapshot.mftRecords<<"\nMFT directory references: "<<snapshot.mftDirectories
                    <<"\nMFT scheduling hints used: "<<snapshot.mftHints<<"\nMFT index elapsed ms: "<<snapshot.mftElapsedMs
                    <<"\nMFT Win32 error: "<<snapshot.mftError<<'\n';
            }
            return snapshot.rootFailed ? 1 : 0;
        }
        const auto volumes = diskman::enumerateLocalVolumes();
        for (const auto& v : volumes) {
            std::cout << utf8(v.root) << "  " << utf8(v.label) << "  " << utf8(v.fileSystem);
            if (v.accessible) {
                std::cout << "  used " << utf8(diskman::formatBytes(v.usedBytes()))
                          << " / " << utf8(diskman::formatBytes(v.totalBytes))
                          << "  free " << utf8(diskman::formatBytes(v.freeBytes));
            } else {
                std::cout << "  unavailable (Win32 " << v.errorCode << ')';
            }
            std::cout << '\n';
        }
    } catch (const std::exception& e) {
        std::cerr << "DiskMan: " << e.what() << '\n';
        return 1;
    }
}
