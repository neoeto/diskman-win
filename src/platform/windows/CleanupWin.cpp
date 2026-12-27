#include "core/Cleanup.h"
#include <Windows.h>
#include <shlobj.h>
#include <algorithm>
#include <cstring>
#include <cwctype>
#include <deque>
#include <utility>

namespace diskman {
namespace {
constexpr DWORD unsafeAttributes = FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_SYSTEM |
    FILE_ATTRIBUTE_READONLY | FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_OFFLINE | FILE_ATTRIBUTE_ENCRYPTED;
constexpr std::uint64_t ticksPerDay = 86400ULL * 10000000ULL;
constexpr std::size_t entryLimit = 100000, candidateLimit = 10000, depthLimit = 16;
struct Handle {
    HANDLE value = INVALID_HANDLE_VALUE;
    Handle() = default;
    explicit Handle(HANDLE h) : value(h) {}
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
    Handle(Handle&& other) noexcept : value(std::exchange(other.value, INVALID_HANDLE_VALUE)) {}
    Handle& operator=(Handle&& other) noexcept {
        if (this != &other) { close(); value = std::exchange(other.value, INVALID_HANDLE_VALUE); }
        return *this;
    }
    ~Handle() { close(); }
    void close() { if (value != INVALID_HANDLE_VALUE) { CloseHandle(value); value = INVALID_HANDLE_VALUE; } }
    explicit operator bool() const { return value != INVALID_HANDLE_VALUE; }
};
struct FindHandle {
    HANDLE value = INVALID_HANDLE_VALUE;
    ~FindHandle() { if (value != INVALID_HANDLE_VALUE) FindClose(value); }
};
struct ErrorMode {
    DWORD old = 0;
    bool set = SetThreadErrorMode(SEM_FAILCRITICALERRORS | SEM_NOOPENFILEERRORBOX, &old) != FALSE;
    ~ErrorMode() { if (set) SetThreadErrorMode(old, nullptr); }
};
std::wstring join(std::wstring_view path, std::wstring_view name) {
    std::wstring result(path);
    if (!result.empty() && result.back() != L'\\') result += L'\\';
    result.append(name);
    return result;
}
std::wstring native(const std::wstring& path) { return L"\\\\?\\" + path; }
bool samePath(const std::wstring& a, const std::wstring& b) {
    return CompareStringOrdinal(a.c_str(), static_cast<int>(a.size()), b.c_str(),
        static_cast<int>(b.size()), TRUE) == CSTR_EQUAL;
}
bool safeSegment(std::wstring_view name) {
    return !name.empty() && name != L"." && name != L".." && name.back() != L' ' && name.back() != L'.' &&
        name.find_first_of(L"\\/:*?\"<>|") == std::wstring_view::npos &&
        name.find(L'\0') == std::wstring_view::npos;
}
bool splitRelative(std::wstring_view path, std::vector<std::wstring>& parts) {
    if (path.empty()) return false;
    while (!path.empty()) {
        const auto end = path.find(L'\\');
        const auto part = path.substr(0, end);
        if (!safeSegment(part)) return false;
        parts.emplace_back(part);
        if (end == std::wstring_view::npos) return true;
        path.remove_prefix(end + 1);
    }
    return false; // Trailing separator.
}
bool allowedName(const CleanupRule& rule, std::wstring_view name) {
    if (!safeSegment(name)) return false;
    if (rule.match == CleanupMatch::cacheFile) return true;
    const auto dot = name.rfind(L'.');
    if (dot == std::wstring_view::npos) return false;
    std::wstring ext(name.substr(dot));
    std::transform(ext.begin(), ext.end(), ext.begin(), [](wchar_t c) { return std::towlower(c); });
    return ext == L".tmp" || ext == L".temp";
}
std::wstring finalPath(HANDLE handle) {
    const DWORD required = GetFinalPathNameByHandleW(handle, nullptr, 0, FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);
    if (!required) return {};
    std::wstring result(required, L'\0');
    const DWORD length = GetFinalPathNameByHandleW(handle, result.data(), required, FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);
    if (!length || length >= required) return {};
    result.resize(length);
    return result;
}
bool readIdentity(HANDLE handle, FileIdentity& identity) {
    FILE_ID_INFO id{};
    if (!GetFileInformationByHandleEx(handle, FileIdInfo, &id, sizeof(id))) return false;
    identity.volume = id.VolumeSerialNumber;
    std::memcpy(identity.file.data(), id.FileId.Identifier, identity.file.size());
    return std::any_of(identity.file.begin(), identity.file.end(), [](auto n) { return n != 0; });
}
bool directoryHandle(HANDLE handle) {
    FILE_ATTRIBUTE_TAG_INFO info{};
    return GetFileInformationByHandleEx(handle, FileAttributeTagInfo, &info, sizeof(info)) &&
        (info.FileAttributes & FILE_ATTRIBUTE_DIRECTORY) && !(info.FileAttributes & FILE_ATTRIBUTE_REPARSE_POINT);
}
struct DirectoryGuard {
    std::vector<Handle> handles;
    FileIdentity identity;
    std::wstring canonical;
};
// Open and retain every ancestor, disallowing delete-sharing. Every component
// must be a real directory on a local fixed volume and resolve to the expected
// path. The target file is additionally verified and removed by its handle.
bool guardDirectory(const std::wstring& path, DirectoryGuard& result) {
    if (path.size() < 3 || path[1] != L':' || path[2] != L'\\' ||
        GetDriveTypeW(path.substr(0, 3).c_str()) != DRIVE_FIXED) return false;
    std::vector<std::wstring> parts;
    if (path.size() > 3 && !splitRelative(std::wstring_view(path).substr(3), parts)) return false;
    auto current = path.substr(0, 3);
    auto open = [&](const std::wstring& expected) {
        Handle h(CreateFileW(native(expected).c_str(), FILE_READ_ATTRIBUTES,
            FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
            FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
        if (!h || !directoryHandle(h.value)) return false;
        const auto resolved = finalPath(h.value);
        if (resolved.empty() || !samePath(resolved, native(expected))) return false;
        result.handles.push_back(std::move(h));
        result.canonical = resolved;
        return true;
    };
    if (!open(current)) return false;
    for (const auto& part : parts) {
        current = join(current, part);
        if (!open(current)) return false;
    }
    return readIdentity(result.handles.back().value, result.identity);
}
std::uint64_t nowTicks() {
    FILETIME time{};
    GetSystemTimeAsFileTime(&time);
    return (static_cast<std::uint64_t>(time.dwHighDateTime) << 32) | time.dwLowDateTime;
}
bool older(std::int64_t time, unsigned days, std::uint64_t now) {
    const auto age = ticksPerDay * static_cast<std::uint64_t>(days);
    return time > 0 && now > age && static_cast<std::uint64_t>(time) <= now - age;
}
bool inspectFile(HANDLE handle, const CleanupRule& rule, const std::wstring& expected,
                 std::uint64_t now, CleanupCandidate& candidate) {
    FILE_BASIC_INFO basic{};
    FILE_STANDARD_INFO standard{};
    if (!GetFileInformationByHandleEx(handle, FileBasicInfo, &basic, sizeof(basic)) ||
        !GetFileInformationByHandleEx(handle, FileStandardInfo, &standard, sizeof(standard)) ||
        !readIdentity(handle, candidate.identity)) return false;
    if (basic.FileAttributes & (unsafeAttributes | FILE_ATTRIBUTE_DIRECTORY) ||
        standard.Directory || standard.DeletePending || standard.NumberOfLinks != 1 ||
        standard.EndOfFile.QuadPart < 0 || standard.AllocationSize.QuadPart < 0 ||
        !older(basic.CreationTime.QuadPart, rule.minAgeDays, now) ||
        !older(basic.LastWriteTime.QuadPart, rule.minAgeDays, now)) return false;
    candidate.canonicalPath = finalPath(handle);
    if (candidate.canonicalPath.empty() || !samePath(candidate.canonicalPath, native(expected))) return false;
    candidate.logicalBytes = static_cast<std::uint64_t>(standard.EndOfFile.QuadPart);
    candidate.allocatedBytes = static_cast<std::uint64_t>(standard.AllocationSize.QuadPart);
    candidate.created = basic.CreationTime.QuadPart;
    candidate.written = basic.LastWriteTime.QuadPart;
    candidate.changed = basic.ChangeTime.QuadPart;
    return true;
}
bool sameCandidate(const CleanupCandidate& a, const CleanupCandidate& b) {
    return a.identity == b.identity && a.canonicalPath == b.canonicalPath &&
        a.logicalBytes == b.logicalBytes && a.allocatedBytes == b.allocatedBytes &&
        a.created == b.created && a.written == b.written && a.changed == b.changed;
}
void reset(CleanupProgress& progress) {
    progress.inspected = 0; progress.candidates = 0; progress.allocatedBytes = 0; progress.processed = 0;
}
}

std::vector<CleanupRule> defaultCleanupRules() {
    PWSTR folder = nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_LocalAppData, KF_FLAG_DONT_VERIFY, nullptr, &folder)) || !folder) {
        if (folder) CoTaskMemFree(folder);
        return {};
    }
    std::wstring local(folder);
    CoTaskMemFree(folder);
    while (local.size() > 3 && local.back() == L'\\') local.pop_back();
    return {
        {"windows.user-temp", L"用户临时文件", L"只扫描创建和修改均超过14天的 .tmp / .temp 文件", join(local,L"Temp"), CleanupMatch::temporaryExtension, CleanupRisk::cautious,14},
        {"windows.directx-cache", L"DirectX 着色器缓存", L"超过7天的着色器缓存；清理后应用可能重新编译", join(local,L"D3DSCache"), CleanupMatch::cacheFile, CleanupRisk::applicationCache,7},
        {"edge.default-cache", L"Microsoft Edge 缓存", L"仅默认配置的 Cache_Data；建议先退出浏览器", join(local,L"Microsoft\\Edge\\User Data\\Default\\Cache\\Cache_Data"), CleanupMatch::cacheFile, CleanupRisk::applicationCache,7},
        {"chrome.default-cache", L"Google Chrome 缓存", L"仅默认配置的 Cache_Data；不涉及 Cookie、历史或密码", join(local,L"Google\\Chrome\\User Data\\Default\\Cache\\Cache_Data"), CleanupMatch::cacheFile, CleanupRisk::applicationCache,7}
    };
}
CleanupPlan scanCleanup(const std::vector<CleanupRule>& rules, std::stop_token stop, CleanupProgress& progress) {
    const ErrorMode quiet;
    reset(progress);
    CleanupPlan plan;
    const auto now = nowTicks();
    for (const auto& rule : rules) {
        if (stop.stop_requested()) break;
        CleanupGroup group;
        group.rule = rule;
        DirectoryGuard root;
        if (!guardDirectory(rule.root, root)) {
            plan.groups.push_back(std::move(group));
            continue;
        }
        group.available = true;
        group.rootIdentity = root.identity;
        group.canonicalRoot = root.canonical;
        struct Work { std::wstring relative; std::size_t depth; };
        std::deque<Work> work{{L"", 0}};
        std::size_t inspected = 0;
        while (!work.empty() && !stop.stop_requested() && !group.limited) {
            auto task = std::move(work.front()); work.pop_front();
            const auto directory = join(rule.root, task.relative);
            // join(root, "") appends a separator; keep the root spelling stable.
            const auto current = task.relative.empty() ? rule.root : directory;
            DirectoryGuard directoryLock;
            if (!task.relative.empty() && !guardDirectory(current, directoryLock)) { ++group.errors; continue; }
            WIN32_FIND_DATAW data{};
            FindHandle find;
            find.value = FindFirstFileExW(join(native(current), L"*").c_str(), FindExInfoBasic,
                &data, FindExSearchNameMatch, nullptr, 0);
            if (find.value == INVALID_HANDLE_VALUE) {
                if (GetLastError() != ERROR_FILE_NOT_FOUND) ++group.errors;
                continue;
            }
            do {
                if (stop.stop_requested()) break;
                const std::wstring_view name(data.cFileName);
                if (name == L"." || name == L"..") continue;
                ++inspected; ++progress.inspected;
                if (inspected > entryLimit || group.files.size() >= candidateLimit) { group.limited = true; break; }
                if (!safeSegment(name) || (data.dwFileAttributes & unsafeAttributes)) { ++group.skipped; continue; }
                const auto relative = join(task.relative, name);
                if (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                    if (task.depth < depthLimit) work.push_back({relative, task.depth + 1});
                    else { group.limited = true; }
                    continue;
                }
                if (!allowedName(rule, name)) continue;
                const auto expected = join(rule.root, relative);
                Handle file(CreateFileW(native(expected).c_str(), FILE_READ_ATTRIBUTES,
                    FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                    FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
                CleanupCandidate candidate;
                if (!file || !inspectFile(file.value, rule, expected, now, candidate) ||
                    candidate.identity.volume != group.rootIdentity.volume) { ++group.skipped; continue; }
                candidate.relativePath = relative;
                group.logicalBytes += candidate.logicalBytes;
                group.allocatedBytes += candidate.allocatedBytes;
                ++progress.candidates; progress.allocatedBytes += candidate.allocatedBytes;
                group.files.push_back(std::move(candidate));
            } while (!group.limited && FindNextFileW(find.value, &data));
            if (!stop.stop_requested() && !group.limited && GetLastError() != ERROR_NO_MORE_FILES)
                ++group.errors;
        }
        plan.groups.push_back(std::move(group));
    }
    plan.cancelled = stop.stop_requested();
    return plan;
}

CleanupReport executeCleanup(const CleanupPlan& plan, const std::vector<bool>& selected,
                             std::stop_token stop, CleanupProgress& progress) {
    const ErrorMode quiet;
    progress.processed = 0;
    CleanupReport report;
    if (plan.cancelled || selected.size() != plan.groups.size()) {
        report.notes.push_back(L"Invalid or cancelled plan");
        return report;
    }
    for (std::size_t i = 0; i < selected.size(); ++i)
        if (selected[i]) report.selected += plan.groups[i].files.size();
    const auto now = nowTicks();
    for (std::size_t i = 0; i < plan.groups.size(); ++i) {
        if (!selected[i] || stop.stop_requested()) continue;
        const auto& group = plan.groups[i];
        DirectoryGuard root;
        const bool rootOk = group.available && guardDirectory(group.rule.root, root) &&
            root.identity == group.rootIdentity && root.canonical == group.canonicalRoot;
        auto skip = [&](const CleanupCandidate& candidate, std::wstring_view reason) {
            ++report.skipped;
            if (report.notes.size() < 32)
                report.notes.push_back(join(group.rule.root, candidate.relativePath) + L" — " + std::wstring(reason));
        };
        for (const auto& candidate : group.files) {
            if (stop.stop_requested()) break;
            ++progress.processed;
            std::vector<std::wstring> parts;
            if (!rootOk || !splitRelative(candidate.relativePath, parts) || parts.size() > depthLimit + 1 ||
                !allowedName(group.rule, parts.back())) { skip(candidate,L"Scope invalid"); continue; }
            auto parent = group.rule.root;
            for (std::size_t p = 0; p + 1 < parts.size(); ++p) parent = join(parent, parts[p]);
            DirectoryGuard directory;
            if (parent != group.rule.root &&
                (!guardDirectory(parent, directory) || directory.identity.volume != root.identity.volume)) {
                skip(candidate,L"Parent changed or inaccessible"); continue;
            }
            const auto expected = join(parent, parts.back());
            Handle file(CreateFileW(native(expected).c_str(), DELETE | FILE_READ_ATTRIBUTES, 0,
                nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
            CleanupCandidate actual;
            if (!file || !inspectFile(file.value, group.rule, expected, now, actual) ||
                actual.identity.volume != root.identity.volume || !sameCandidate(candidate, actual)) {
                skip(candidate,L"Changed, shared, in use, or inaccessible"); continue;
            }
            if (stop.stop_requested()) break;
            FILE_DISPOSITION_INFO disposition{};
            disposition.DeleteFile = TRUE;
            if (!SetFileInformationByHandle(file.value, FileDispositionInfo, &disposition, sizeof(disposition))) {
                skip(candidate,L"Windows refused removal"); continue;
            }
            file.close();
            ++report.removed;
            report.removedAllocation += actual.allocatedBytes;
        }
    }
    report.cancelled = stop.stop_requested();
    return report;
}
}
