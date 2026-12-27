#include "core/VolumeInfo.h"
#include <Windows.h>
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
