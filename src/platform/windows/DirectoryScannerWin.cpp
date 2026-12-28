#include "core/DirectoryScanner.h"
#include "core/NtfsMft.h"
#include <Windows.h>
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstring>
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
struct FileHandle {
    HANDLE value = INVALID_HANDLE_VALUE;
    ~FileHandle() { if (value != INVALID_HANDLE_VALUE) CloseHandle(value); }
};
struct ThreadErrorMode {
    DWORD old = 0;
    bool changed = SetThreadErrorMode(SEM_FAILCRITICALERRORS | SEM_NOOPENFILEERRORBOX, &old) != FALSE;
    ~ThreadErrorMode() { if (changed) SetThreadErrorMode(old, nullptr); }
};
struct Task { NodeId id; std::wstring path; std::uint64_t order=mftUnknownOrder; };
struct Entry {
    std::wstring name;
    std::uint64_t bytes;
    bool directory;
    std::uint64_t allocation = 0;
    bool allocationKnown = false;
    FileIdentity identity;
    std::uint64_t modifiedTicks = 0;
    std::uint64_t order = mftUnknownOrder;
};
}

ScanSnapshot scanDirectory(const std::wstring& root, std::stop_token stop,
                           ScanProgress& progress, unsigned workers, ScanMode mode) {
    const ThreadErrorMode quiet;
    const auto began = std::chrono::steady_clock::now();
    progress.files = 0; progress.directories = 0; progress.bytes = 0;
    progress.errors = 0; progress.skipped = 0;
    progress.metadataDirectories = 0; progress.legacyDirectories = 0;
    progress.mftStatus=MftStatus::notRequested;progress.mftRecords=0;progress.mftDirectories=0;
    progress.mftHints=0;progress.mftElapsedMs=0;progress.mftError=0;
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
    MftIndex mft;
    if(mode==ScanMode::mftAssisted){
        mft=readMftIndex(snapshot.root,stop,progress);
        if(mft.status==MftStatus::ready){
            // Bounded preallocation reduces relocation of the compact node arena.
            try{snapshot.nodes.reserve(static_cast<std::size_t>(std::min<std::uint64_t>(mft.records,500000)));}
            catch(const std::bad_alloc&){} // Capacity is an optimization only.
        }
    }
    const bool mftReady=mft.status==MftStatus::ready;
    ScanNode rootNode;
    rootNode.nameLength = static_cast<std::uint32_t>(snapshot.root.size());
    rootNode.directory = true;
    snapshot.nodes.push_back(rootNode);
    progress.directories = 1;
    // Standard mode keeps its FIFO. The experimental MFT mode schedules only
    // directories discovered through the same access-checked traversal, ordered
    // by matched MFT record ordinal. Unmatched/new directories remain eligible.
    std::deque<Task> queue;
    std::vector<Task> mftQueue;
    const auto lowerPriority=[](const Task& a,const Task& b){return a.order!=b.order?a.order>b.order:a.id>b.id;};
    auto enqueue=[&](Task task){
        if(mftReady){mftQueue.push_back(std::move(task));std::push_heap(mftQueue.begin(),mftQueue.end(),lowerPriority);}
        else queue.push_back(std::move(task));
    };
    auto empty=[&]{return mftReady?mftQueue.empty():queue.empty();};
    auto take=[&]{
        if(mftReady){std::pop_heap(mftQueue.begin(),mftQueue.end(),lowerPriority);auto task=std::move(mftQueue.back());mftQueue.pop_back();return task;}
        auto task=std::move(queue.front());queue.pop_front();return task;
    };
    enqueue({0,native});
    std::mutex mutex;
    std::condition_variable wake;
    unsigned active = 0;
    bool failed = false;
    std::exception_ptr failure;
    std::vector<FileIdentityRecord> identities;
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
            ScanNode node;
            node.bytes = entry.bytes;
            node.allocatedBytes = entry.allocationKnown ? entry.allocation : 0;
            node.modifiedTicks = entry.modifiedTicks;
            node.nameOffset = offset;
            node.nameLength = static_cast<std::uint32_t>(entry.name.size());
            node.parent = task.id;
            node.nextSibling = previous;
            node.directory = entry.directory;
            node.unknownAllocation = !entry.directory && !entry.allocationKnown ? 1 : 0;
            snapshot.nodes.push_back(node);
            snapshot.nodes[task.id].firstChild = id;
            if (entry.directory) {
                ++directories;
                if (!stop.stop_requested()) {
                    if(entry.order!=mftUnknownOrder)++progress.mftHints;
                    enqueue({id,join(task.path,entry.name),entry.order});
                }
            } else {
                if (entry.allocationKnown) identities.push_back({entry.identity, id});
                ++files;
                bytes += entry.bytes;
            }
        }
        progress.files += files; progress.directories += directories; progress.bytes += bytes;
        batch.clear();
        wake.notify_all();
    };
    // Extended directory records provide size and 128-bit file ID in a single
    // batched query. A fallback is allowed only before the first successful read.
    auto extended = [&](const Task& task) -> bool {
        FileHandle handle;
        handle.value = CreateFileW(task.path.c_str(), FILE_LIST_DIRECTORY | FILE_READ_ATTRIBUTES,
            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
            FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
        if (handle.value == INVALID_HANDLE_VALUE) return false;
        FILE_ATTRIBUTE_TAG_INFO tag{};
        if (!GetFileInformationByHandleEx(handle.value, FileAttributeTagInfo, &tag, sizeof(tag))) return false;
        if (tag.FileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) { ++progress.skipped; return true; }
        FILE_ID_INFO volume{};
        const bool identityAvailable = GetFileInformationByHandleEx(handle.value, FileIdInfo, &volume, sizeof(volume)) != FALSE;
        // uint64_t provides the required alignment for variable-length records.
        std::array<std::uint64_t, 8192> buffer{};
        auto* bytes = reinterpret_cast<const std::byte*>(buffer.data());
        constexpr auto capacity = sizeof(buffer);
        constexpr auto header = offsetof(FILE_ID_EXTD_DIR_INFO, FileName);
        std::vector<Entry> batch;
        batch.reserve(256);
        bool started = false;
        for (;;) {
            if (stop.stop_requested()) break;
            if (!GetFileInformationByHandleEx(handle.value, FileIdExtdDirectoryInfo,
                    buffer.data(), static_cast<DWORD>(capacity))) {
                const DWORD error = GetLastError();
                if (error == ERROR_NO_MORE_FILES || error == ERROR_FILE_NOT_FOUND) {
                    if (!started) ++progress.metadataDirectories;
                    break;
                }
                if (!started) return false;
                issue(task, error);
                break;
            }
            if (!started) { started = true; ++progress.metadataDirectories; }
            std::size_t offset = 0;
            for (;;) {
                if (stop.stop_requested()) break;
                if (capacity - offset < header) { issue(task, ERROR_INVALID_DATA); commit(task, batch); return true; }
                const auto* info = reinterpret_cast<const FILE_ID_EXTD_DIR_INFO*>(bytes + offset);
                const std::size_t recordBytes = info->NextEntryOffset ? info->NextEntryOffset : capacity - offset;
                if (recordBytes < header || recordBytes > capacity - offset ||
                    info->FileNameLength % sizeof(wchar_t) != 0 ||
                    info->FileNameLength > recordBytes - header ||
                    (info->NextEntryOffset && info->NextEntryOffset % alignof(std::uint64_t) != 0)) {
                    issue(task, ERROR_INVALID_DATA); commit(task, batch); return true;
                }
                std::wstring_view name(info->FileName, info->FileNameLength / sizeof(wchar_t));
                if (name != L"." && name != L"..") {
                    if (info->FileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) {
                        ++progress.skipped;
                    } else {
                        const bool directory = (info->FileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
                        Entry entry{std::wstring(name),
                            directory || info->EndOfFile.QuadPart < 0 ? 0ULL : static_cast<std::uint64_t>(info->EndOfFile.QuadPart),
                            directory};
                        if (info->LastWriteTime.QuadPart > 0)
                            entry.modifiedTicks = static_cast<std::uint64_t>(info->LastWriteTime.QuadPart);
                        if(directory&&mftReady&&identityAvailable)entry.order=mft.order(volume.VolumeSerialNumber,info->FileId.Identifier);
                        if (!directory && identityAvailable && info->AllocationSize.QuadPart >= 0) {
                            entry.identity.volume = volume.VolumeSerialNumber;
                            std::memcpy(entry.identity.file.data(), info->FileId.Identifier, entry.identity.file.size());
                            entry.allocationKnown = std::any_of(entry.identity.file.begin(), entry.identity.file.end(),
                                [](unsigned char value) { return value != 0; });
                            entry.allocation = static_cast<std::uint64_t>(info->AllocationSize.QuadPart);
                        }
                        batch.push_back(std::move(entry));
                        if (batch.size() >= 256) commit(task, batch);
                    }
                }
                if (info->NextEntryOffset == 0) break;
                offset += info->NextEntryOffset;
            }
        }
        commit(task, batch);
        return true;
    };
    auto enumerate = [&](const Task& task) {
        // Recheck a queued directory before entering it (best effort on a live file system).
        DWORD attr = GetFileAttributesW(task.path.c_str());
        if (attr == INVALID_FILE_ATTRIBUTES) { issue(task, GetLastError()); return; }
        if (attr & FILE_ATTRIBUTE_REPARSE_POINT) { ++progress.skipped; return; }
        if (mode != ScanMode::legacy && extended(task)) return;
        ++progress.legacyDirectories;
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
                    Entry entry{std::wstring(name), bytes, directory};
                    entry.modifiedTicks = (static_cast<std::uint64_t>(data.ftLastWriteTime.dwHighDateTime) << 32) |
                        data.ftLastWriteTime.dwLowDateTime;
                    batch.push_back(std::move(entry));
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
                    wake.wait(lock, [&] { return stop.stop_requested() || failed || !empty() || active == 0; });
                    if (stop.stop_requested() || failed || (empty() && active == 0)) return;
                    task=take();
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
    // Deduplicate only identities we actually observed (volume + 128-bit ID).
    // Use a sorted compact sidecar rather than a per-file hash-table allocation.
    deduplicateFileAllocations(snapshot, identities);
    // Parent indices precede their children, so aggregation needs no recursion.
    auto smallerFirst = [&](NodeId a, NodeId b) { return snapshot.nodes[a].bytes > snapshot.nodes[b].bytes; };
    std::priority_queue<NodeId, std::vector<NodeId>, decltype(smallerFirst)> largest(smallerFirst);
    auto smallerAllocated = [&](NodeId a, NodeId b) { return snapshot.nodes[a].allocatedBytes > snapshot.nodes[b].allocatedBytes; };
    std::priority_queue<NodeId, std::vector<NodeId>, decltype(smallerAllocated)> largestAllocated(smallerAllocated);
    for (std::size_t i = snapshot.nodes.size(); i > 1; --i) {
        const auto id = static_cast<NodeId>(i - 1);
        auto& node = snapshot.nodes[id];
        snapshot.nodes[node.parent].bytes += node.bytes;
        snapshot.nodes[node.parent].allocatedBytes += node.allocatedBytes;
        snapshot.nodes[node.parent].unknownAllocation += node.unknownAllocation;
        if (!node.directory) {
            if (largest.size() < 100) largest.push(id);
            else if (node.bytes > snapshot.nodes[largest.top()].bytes) { largest.pop(); largest.push(id); }
            if (!node.unknownAllocation && !node.sharedLink) {
                if (largestAllocated.size() < 100) largestAllocated.push(id);
                else if (node.allocatedBytes > snapshot.nodes[largestAllocated.top()].allocatedBytes) {
                    largestAllocated.pop(); largestAllocated.push(id);
                }
            }
        }
    }
    while (!largest.empty()) { snapshot.largestFiles.push_back(largest.top()); largest.pop(); }
    std::reverse(snapshot.largestFiles.begin(), snapshot.largestFiles.end());
    while (!largestAllocated.empty()) { snapshot.largestAllocatedFiles.push_back(largestAllocated.top()); largestAllocated.pop(); }
    std::reverse(snapshot.largestAllocatedFiles.begin(), snapshot.largestAllocatedFiles.end());
    snapshot.files = progress.files.load(); snapshot.directories = progress.directories.load();
    snapshot.errors = progress.errors.load(); snapshot.skipped = progress.skipped.load();
    snapshot.metadataDirectories = progress.metadataDirectories.load();
    snapshot.legacyDirectories = progress.legacyDirectories.load();
    snapshot.mftStatus=progress.mftStatus.load();snapshot.mftRecords=progress.mftRecords.load();snapshot.mftDirectories=progress.mftDirectories.load();
    snapshot.mftHints=progress.mftHints.load();snapshot.mftElapsedMs=progress.mftElapsedMs.load();snapshot.mftError=progress.mftError.load();
    snapshot.cancelled = stop.stop_requested();
    snapshot.elapsedMs = static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - began).count());
    return snapshot;
}
}
