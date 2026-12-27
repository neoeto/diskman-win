#include "core/VolumeInfo.h"
#include <Windows.h>
#include <array>
#include <stdexcept>
#include <system_error>

namespace diskman {
namespace {
class SilentErrorMode {
public:
    SilentErrorMode() noexcept
        : changed_(SetThreadErrorMode(SEM_FAILCRITICALERRORS | SEM_NOOPENFILEERRORBOX, &old_) != FALSE) {}
    ~SilentErrorMode() { if (changed_) SetThreadErrorMode(old_, nullptr); }
    SilentErrorMode(const SilentErrorMode&) = delete;
    SilentErrorMode& operator=(const SilentErrorMode&) = delete;
private:
    DWORD old_ = 0;
    bool changed_ = false;
};

DriveKind kindFor(UINT type) noexcept {
    switch (type) {
    case DRIVE_FIXED: return DriveKind::fixed;
    case DRIVE_REMOVABLE: return DriveKind::removable;
    case DRIVE_CDROM: return DriveKind::optical;
    case DRIVE_RAMDISK: return DriveKind::ramdisk;
    default: return DriveKind::unknown;
    }
}
} // namespace

std::vector<VolumeInfo> enumerateLocalVolumes() {
    const SilentErrorMode quiet;
    const DWORD mask = GetLogicalDrives();
    if (mask == 0)
        throw std::system_error(static_cast<int>(GetLastError()), std::system_category(), "GetLogicalDrives");
    std::vector<VolumeInfo> volumes;
    for (unsigned i = 0; i < 26; ++i) {
        if ((mask & (1UL << i)) == 0) continue;
        VolumeInfo info;
        info.root = {static_cast<wchar_t>(L'A' + i), L':', L'\\'};
        const UINT type = GetDriveTypeW(info.root.c_str());
        if (type == DRIVE_REMOTE || type == DRIVE_NO_ROOT_DIR) continue;
        info.kind = kindFor(type);

        ULARGE_INTEGER callerFree{}, total{}, free{};
        if (GetDiskFreeSpaceExW(info.root.c_str(), &callerFree, &total, &free)) {
            info.accessible = true;
            info.totalBytes = total.QuadPart;
            info.freeBytes = callerFree.QuadPart;
            info.volumeFreeBytes = free.QuadPart;
        } else {
            info.errorCode = GetLastError();
        }
        std::array<wchar_t, MAX_PATH + 1> label{}, fs{};
        if (info.accessible) {
            if (GetVolumeInformationW(info.root.c_str(), label.data(), static_cast<DWORD>(label.size()),
                    nullptr, nullptr, nullptr, fs.data(), static_cast<DWORD>(fs.size()))) {
                info.label = label.data();
                info.fileSystem = fs.data();
            } else {
                info.metadataErrorCode = GetLastError();
            }
        }
        volumes.push_back(std::move(info));
    }
    return volumes;
}
} // namespace diskman
