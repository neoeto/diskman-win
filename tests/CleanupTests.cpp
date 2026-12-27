#include "core/Cleanup.h"
#include <Windows.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace fs = std::filesystem;
int main() {
    const auto dir = fs::temp_directory_path() / (L"DiskManCleanupTest-" +
        std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount64()));
    if (!fs::create_directory(dir)) throw std::runtime_error("fixture creation failed");
    struct Fixture { fs::path path; ~Fixture() { std::error_code ec; fs::remove_all(path, ec); } } fixture{dir};
    const auto root = dir / L"allowed", other = dir / L"outside";
    fs::create_directory(root); fs::create_directory(other); fs::create_directory(root / L"nested");
    auto write = [](const fs::path& path, bool old, const char* bytes = "sample test data") {
        { std::ofstream file(path, std::ios::binary); file << bytes; if (!file) throw std::runtime_error("write failed"); }
        if (!old) return;
        FILETIME time{};
        GetSystemTimeAsFileTime(&time);
        ULARGE_INTEGER stamp{};
        stamp.HighPart = time.dwHighDateTime; stamp.LowPart = time.dwLowDateTime;
        stamp.QuadPart -= 30ULL * 86400 * 10000000;
        time.dwHighDateTime = stamp.HighPart; time.dwLowDateTime = stamp.LowPart;
        HANDLE handle = CreateFileW(path.c_str(), FILE_WRITE_ATTRIBUTES, 0, nullptr, OPEN_EXISTING, 0, nullptr);
        if (handle == INVALID_HANDLE_VALUE) throw std::runtime_error("open fixture failed");
        const bool ok = SetFileTime(handle, &time, nullptr, &time) != FALSE;
        CloseHandle(handle);
        if (!ok) throw std::runtime_error("set fixture age failed");
    };
    write(root / L"delete.tmp", true);
    write(root / L"nested" / L"second.temp", true);
    write(root / L"changed.tmp", true);
    write(root / L"replaced.tmp", true);
    write(root / L"locked.tmp", true);
    write(root / L"recent.tmp", false);
    write(root / L"document.txt", true);
    write(other / L"outside.tmp", true);
    int failures = 0;
    auto expect = [&](bool ok, const char* msg) { if (!ok) { ++failures; std::cerr << "FAIL: " << msg << '\n'; } };
    diskman::CleanupRule rule{"test.temp", L"Fixture", L"Fixture only", root.wstring(),
        diskman::CleanupMatch::temporaryExtension, diskman::CleanupRisk::cautious, 14};
    std::stop_source stop;
    diskman::CleanupProgress progress;
    auto plan = diskman::scanCleanup({rule}, stop.get_token(), progress);
    expect(plan.groups.size() == 1 && plan.groups[0].available, "allowed root opened");
    if (plan.groups.empty() || !plan.groups[0].available) return 1;
    expect(plan.groups[0].files.size() == 5, "only old matching files");
    expect(fs::exists(root / L"delete.tmp"), "scan is read-only");
    auto empty = diskman::executeCleanup(plan, {false}, stop.get_token(), progress);
    expect(empty.selected == 0 && empty.removed == 0, "unchecked group not removed");
    auto forged = plan;
    forged.groups[0].files[0].relativePath = L"..\\outside\\outside.tmp";
    forged.groups[0].files.resize(1);
    auto blocked = diskman::executeCleanup(forged, {true}, stop.get_token(), progress);
    expect(blocked.removed == 0 && fs::exists(other / L"outside.tmp"), "relative traversal refused");
    write(root / L"changed.tmp", true, "changed content after preview");
    fs::rename(root / L"replaced.tmp", other / L"original.tmp");
    write(root / L"replaced.tmp", true);
    HANDLE lock = CreateFileW((root / L"locked.tmp").c_str(), GENERIC_READ, FILE_SHARE_READ,
        nullptr, OPEN_EXISTING, 0, nullptr);
    expect(lock != INVALID_HANDLE_VALUE, "locked sample opened");
    auto report = diskman::executeCleanup(plan, {true}, stop.get_token(), progress);
    if (lock != INVALID_HANDLE_VALUE) CloseHandle(lock);
    expect(report.selected == 5 && report.removed == 2 && report.skipped == 3, "only unchanged unlocked candidates removed");
    expect(!fs::exists(root / L"delete.tmp") && !fs::exists(root / L"nested" / L"second.temp"), "approved fixture files removed");
    expect(fs::exists(root / L"nested"), "directories never deleted");
    expect(fs::exists(root / L"changed.tmp") && fs::exists(root / L"replaced.tmp") && fs::exists(other / L"original.tmp") && fs::exists(root / L"locked.tmp") &&
        fs::exists(root / L"recent.tmp") && fs::exists(root / L"document.txt") && fs::exists(other / L"outside.tmp"),
        "changed, locked, recent, nonmatching and outside files preserved");
    // Root identity must survive from plan through execution.
    const auto rootPlan = diskman::scanCleanup({rule}, stop.get_token(), progress);
    auto mismatched = rootPlan;
    mismatched.groups[0].rootIdentity.file[0] ^= 0xff;
    auto wrong = diskman::executeCleanup(mismatched, {true}, stop.get_token(), progress);
    expect(wrong.removed == 0 && fs::exists(root / L"locked.tmp"), "root identity mismatch refused");
    stop.request_stop();
    auto cancelled = diskman::scanCleanup({rule}, stop.get_token(), progress);
    expect(cancelled.cancelled, "scan cancellation");
    auto noDelete = diskman::executeCleanup(rootPlan, {true}, stop.get_token(), progress);
    expect(noDelete.cancelled && noDelete.removed == 0, "execution cancellation");
    std::cout << "Fixture: " << report.removed << " removed, " << report.skipped << " preserved\n";
    return failures ? 1 : 0;
}
