#include "core/DirectoryScanner.h"
#include <Windows.h>
#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <exception>
#include <mutex>
#include <queue>
#include <stdexcept>
#include <system_error>
#include <thread>

namespace diskman {
namespace {
std::wstring normalizeRoot(const std::wstring& path) {
    if (path.empty() || path.find(L'\0') != std::wstring::npos)
        throw std::invalid_argument("Invalid scan path");
    const auto required = GetFullPathNameW(path.c_str(), 0, nullptr, nullptr);
    if (!required) throw std::system_error(GetLastError(), std::system_category());
    std::wstring result(required, L'\0');
    const auto length = GetFullPathNameW(path.c_str(), required, result.data(), nullptr);
    if (!length || length >= required)
        throw std::runtime_error("Cannot normalize scan path");
    result.resize(length);
    if (result.size() < 3 || result[1] != L':' || result[2] != L'\\')
        throw std::invalid_argument("Only local drive paths are supported");
    if (GetDriveTypeW(result.substr(0, 3).c_str()) == DRIVE_REMOTE)
        throw std::invalid_argument("Network drives are not supported");
    while (result.size() > 3 && result.back() == L'\\') result.pop_back();
    return result;
}
std::wstring join(const std::wstring& path, std::wstring_view name) {
    auto result = path;
    if (result.back() != L'\\') result += L'\\';
    result.append(name);
    return result;
}
struct FindHandle {
    HANDLE value = INVALID_HANDLE_VALUE;
    ~FindHandle() { if (value != INVALID_HANDLE_VALUE) FindClose(value); }
};
struct ThreadErrorMode {
    DWORD old = 0;
    bool changed = SetThreadErrorMode(SEM_FAILCRITICALERRORS | SEM_NOOPENFILEERRORBOX, &old) != FALSE;
    ~ThreadErrorMode() { if (changed) SetThreadErrorMode(old, nullptr); }
};
struct Task { NodeId id; std::wstring path; };
struct Entry { std::wstring name; std::uint64_t bytes; bool directory; };
}

ScanSnapshot scanDirectory(const std::wstring& root, std::stop_token stop,
                           ScanProgress& progress, unsigned workers) {
    const ThreadErrorMode quiet;
    const auto began = std::chrono::steady_clock::now();
    progress.files = 0; progress.directories = 0; progress.bytes = 0;
    progress.errors = 0; progress.skipped = 0;
    ScanSnapshot snapshot;
    snapshot.root = normalizeRoot(root);
    const std::wstring native = L"\\\\?\\" + snapshot.root;
    const DWORD attributes = GetFileAttributesW(native.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES || !(attributes & FILE_ATTRIBUTE_DIRECTORY)
        || (attributes & FILE_ATTRIBUTE_REPARSE_POINT)) {
        const DWORD code = attributes == INVALID_FILE_ATTRIBUTES ? GetLastError() : ERROR_DIRECTORY;
        snapshot.rootFailed = true;
        snapshot.errors = 1; progress.errors = 1;
        snapshot.issues.push_back({snapshot.root, code});
        return snapshot;
    }
    snapshot.names = snapshot.root;
    snapshot.nodes.push_back({0, 0, static_cast<std::uint32_t>(snapshot.root.size()), noNode, noNode, noNode, true});
    progress.directories = 1;
    std::deque<Task> queue{{0, native}};
    std::mutex mutex;
    std::condition_variable wake;
    unsigned active = 0;
    bool failed = false;
    std::exception_ptr failure;
    std::stop_callback onStop(stop, [&] { std::lock_guard lock(mutex); wake.notify_all(); });

    auto issue = [&](const Task& task, DWORD code) {
        std::lock_guard lock(mutex);
        ++progress.errors;
        if (task.id == 0) snapshot.rootFailed = true;
        if (snapshot.issues.size() < 24) snapshot.issues.push_back({task.path.substr(4), code});
    };
    auto commit = [&](const Task& task, std::vector<Entry>& batch) {
        if (batch.empty()) return;
        std::lock_guard lock(mutex);
        std::uint64_t files = 0, directories = 0, bytes = 0;
        for (auto& entry : batch) {
            if (snapshot.nodes.size() >= noNode ||
                snapshot.names.size() + entry.name.size() > std::numeric_limits<std::uint32_t>::max())
                throw std::length_error("Scan index limit exceeded");
            const auto id = static_cast<NodeId>(snapshot.nodes.size());
            const auto offset = static_cast<std::uint32_t>(snapshot.names.size());
            snapshot.names.append(entry.name);
            const auto previous = snapshot.nodes[task.id].firstChild;
            snapshot.nodes.push_back({entry.bytes, offset, static_cast<std::uint32_t>(entry.name.size()),
                                      task.id, noNode, previous, entry.directory});
            snapshot.nodes[task.id].firstChild = id;
            if (entry.directory) {
                ++directories;
                if (!stop.stop_requested()) queue.push_back({id, join(task.path, entry.name)});
            } else {
                ++files;
                bytes += entry.bytes;
            }
        }
        progress.files += files; progress.directories += directories; progress.bytes += bytes;
        batch.clear();
        wake.notify_all();
    };
    auto enumerate = [&](const Task& task) {
        // Recheck a queued directory before entering it (best effort on a live file system).
        DWORD attr = GetFileAttributesW(task.path.c_str());
        if (attr == INVALID_FILE_ATTRIBUTES) { issue(task, GetLastError()); return; }
        if (attr & FILE_ATTRIBUTE_REPARSE_POINT) { ++progress.skipped; return; }
        WIN32_FIND_DATAW data{};
        const auto wildcard = join(task.path, L"*");
        FindHandle find;
        find.value = FindFirstFileExW(wildcard.c_str(), FindExInfoBasic, &data,
                    FindExSearchNameMatch, nullptr, FIND_FIRST_EX_LARGE_FETCH);
        if (find.value == INVALID_HANDLE_VALUE && GetLastError() == ERROR_INVALID_PARAMETER)
            find.value = FindFirstFileExW(wildcard.c_str(), FindExInfoBasic, &data,
                    FindExSearchNameMatch, nullptr, 0);
        if (find.value == INVALID_HANDLE_VALUE) {
            const DWORD code = GetLastError();
            if (code != ERROR_FILE_NOT_FOUND) issue(task, code);
            return;
        }
        std::vector<Entry> batch;
        batch.reserve(256);
        for (;;) {
            if (stop.stop_requested()) break;
            std::wstring_view name(data.cFileName);
            if (name != L"." && name != L"..") {
                if (data.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) {
                    ++progress.skipped;
                } else {
                    const bool directory = (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
                    const auto bytes = directory ? 0ULL :
                        (static_cast<std::uint64_t>(data.nFileSizeHigh) << 32) | data.nFileSizeLow;
                    batch.push_back({std::wstring(name), bytes, directory});
                    if (batch.size() == 256) commit(task, batch);
                }
            }
            if (!FindNextFileW(find.value, &data)) {
                const DWORD code = GetLastError();
                if (code != ERROR_NO_MORE_FILES) issue(task, code);
                break;
            }
        }
        commit(task, batch);
    };
    auto worker = [&] {
        const ThreadErrorMode quiet;
        try {
            for (;;) {
                Task task;
                {
                    std::unique_lock lock(mutex);
                    wake.wait(lock, [&] { return stop.stop_requested() || failed || !queue.empty() || active == 0; });
                    if (stop.stop_requested() || failed || (queue.empty() && active == 0)) return;
                    task = std::move(queue.front());
                    queue.pop_front();
                    ++active;
                }
                enumerate(task);
                {
                    std::lock_guard lock(mutex);
                    --active;
                    wake.notify_all();
                }
            }
        } catch (...) {
            std::lock_guard lock(mutex);
            failed = true;
            if (!failure) failure = std::current_exception();
            wake.notify_all();
        }
    };
    std::vector<std::jthread> threads;
    const auto count = std::clamp(workers, 1u, 8u);
    try {
        for (unsigned i = 0; i < count; ++i) threads.emplace_back(worker);
    } catch (...) {
        { std::lock_guard lock(mutex); failed = true; }
        wake.notify_all();
        throw;
    }
    for (auto& thread : threads) thread.join();
    if (failure) std::rethrow_exception(failure);
    // Parent indices precede their children, so aggregation needs no recursion.
    auto smallerFirst = [&](NodeId a, NodeId b) { return snapshot.nodes[a].bytes > snapshot.nodes[b].bytes; };
    std::priority_queue<NodeId, std::vector<NodeId>, decltype(smallerFirst)> largest(smallerFirst);
    for (std::size_t i = snapshot.nodes.size(); i > 1; --i) {
        const auto id = static_cast<NodeId>(i - 1);
        auto& node = snapshot.nodes[id];
        snapshot.nodes[node.parent].bytes += node.bytes;
        if (!node.directory) {
            if (largest.size() < 100) largest.push(id);
            else if (node.bytes > snapshot.nodes[largest.top()].bytes) { largest.pop(); largest.push(id); }
        }
    }
    while (!largest.empty()) { snapshot.largestFiles.push_back(largest.top()); largest.pop(); }
    std::reverse(snapshot.largestFiles.begin(), snapshot.largestFiles.end());
    snapshot.files = progress.files.load(); snapshot.directories = progress.directories.load();
    snapshot.errors = progress.errors.load(); snapshot.skipped = progress.skipped.load();
    snapshot.cancelled = stop.stop_requested();
    snapshot.elapsedMs = static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - began).count());
    return snapshot;
}
}
