#include "core/VolumeInfo.h"
#include <algorithm>
#include <array>
#include <iomanip>
#include <sstream>

namespace diskman {

std::uint64_t VolumeInfo::usedBytes() const noexcept {
    return accessible ? totalBytes - std::min(totalBytes, freeBytes) : 0;
}

double VolumeInfo::usageRatio() const noexcept {
    return accessible && totalBytes != 0
        ? static_cast<double>(usedBytes()) / static_cast<double>(totalBytes) : 0.0;
}

std::wstring formatBytes(std::uint64_t bytes) {
    constexpr std::array units{L"B", L"KiB", L"MiB", L"GiB", L"TiB", L"PiB", L"EiB"};
    double value = static_cast<double>(bytes);
    std::size_t unit = 0;
    while (value >= 1024.0 && unit + 1 < units.size()) {
        value /= 1024.0;
        ++unit;
    }
    std::wostringstream out;
    out << std::fixed << std::setprecision(unit == 0 ? 0 : 1) << value << L' ' << units[unit];
    return out.str();
}
} // namespace diskman
