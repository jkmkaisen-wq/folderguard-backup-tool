// ═══════════════════════════════════════════════════════════════
//  FileWatcher.cpp  —  FolderGuard Pro
//  Uses Windows ReadDirectoryChangesW via I/O Completion Ports
//  This is the FASTEST way to watch files on Windows — used by
//  IDEs, antivirus, and sync tools like Dropbox/OneDrive.
// ═══════════════════════════════════════════════════════════════

#include "../include/FileWatcher.h"
#include <iostream>
#include <algorithm>
#include <sstream>

// ── Constructor / Destructor ──────────────────────────────────

FileWatcher::FileWatcher(ChangeCallback callback)
    : callback_(std::move(callback)),
      completionPort_(INVALID_HANDLE_VALUE),
      running_(false) {}

FileWatcher::~FileWatcher() {
    stop();
}

// ── Add a folder to watch ─────────────────────────────────────

bool FileWatcher::addWatch(const std::wstring& folderPath, bool watchSubtree) {
    std::lock_guard<std::mutex> lock(mutex_);

    if (watches_.count(folderPath)) {
        return true; // already watching
    }

    // Open the directory with FILE_FLAG_BACKUP_SEMANTICS
    HANDLE hDir = CreateFileW(
        folderPath.c_str(),
        FILE_LIST_DIRECTORY,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr,
        OPEN_EXISTING,
        FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OVERLAPPED,
        nullptr
    );

    if (hDir == INVALID_HANDLE_VALUE) {
        std::wcerr << L"[FolderGuard] Cannot open folder: " << folderPath
                   << L" Error: " << GetLastError() << std::endl;
        return false;
    }

    // Associate with the I/O completion port
    if (completionPort_ != INVALID_HANDLE_VALUE) {
        CreateIoCompletionPort(hDir, completionPort_,
            (ULONG_PTR)hDir, 0);
    }

    WatchedDir wd;
    wd.path         = folderPath;
    wd.dirHandle    = hDir;
    wd.watchSubtree = watchSubtree;

    watches_[folderPath] = std::move(wd);

    // Issue the first async read
    if (running_.load()) {
        issueRead(watches_[folderPath]);
    }

    std::wcout << L"[FolderGuard] Watching: " << folderPath << std::endl;
    return true;
}

// ── Remove a folder from watching ────────────────────────────

bool FileWatcher::removeWatch(const std::wstring& folderPath) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = watches_.find(folderPath);
    if (it == watches_.end()) return false;

    CancelIo(it->second.dirHandle);
    CloseHandle(it->second.dirHandle);
    watches_.erase(it);
    std::wcout << L"[FolderGuard] Stopped watching: " << folderPath << std::endl;
    return true;
}

// ── Start watching (creates background thread) ────────────────

bool FileWatcher::start() {
    if (running_.load()) return true;

    // Create I/O completion port
    completionPort_ = CreateIoCompletionPort(
        INVALID_HANDLE_VALUE, nullptr, 0, 1
    );

    if (completionPort_ == INVALID_HANDLE_VALUE) {
        std::cerr << "[FolderGuard] Failed to create completion port." << std::endl;
        return false;
    }

    // Associate existing watches with completion port
    {
        std::lock_guard<std::mutex> lock(mutex_);
        for (auto& [path, wd] : watches_) {
            CreateIoCompletionPort(wd.dirHandle, completionPort_,
                (ULONG_PTR)wd.dirHandle, 0);
            issueRead(wd);
        }
    }

    running_ = true;
    watchThread_ = std::thread(&FileWatcher::watchLoop, this);
    std::cout << "[FolderGuard] File watcher started." << std::endl;
    return true;
}

// ── Stop watching ─────────────────────────────────────────────

void FileWatcher::stop() {
    if (!running_.load()) return;
    running_ = false;

    // Post a null completion to wake up the thread
    if (completionPort_ != INVALID_HANDLE_VALUE) {
        PostQueuedCompletionStatus(completionPort_, 0, 0, nullptr);
    }

    if (watchThread_.joinable()) watchThread_.join();

    // Close all directory handles
    std::lock_guard<std::mutex> lock(mutex_);
    for (auto& [path, wd] : watches_) {
        if (wd.dirHandle != INVALID_HANDLE_VALUE) {
            CancelIo(wd.dirHandle);
            CloseHandle(wd.dirHandle);
        }
    }
    watches_.clear();

    if (completionPort_ != INVALID_HANDLE_VALUE) {
        CloseHandle(completionPort_);
        completionPort_ = INVALID_HANDLE_VALUE;
    }

    std::cout << "[FolderGuard] File watcher stopped." << std::endl;
}

// ── Main watch loop (runs in background thread) ───────────────

void FileWatcher::watchLoop() {
    while (running_.load()) {
        DWORD      bytesTransferred = 0;
        ULONG_PTR  completionKey    = 0;
        OVERLAPPED* pOverlapped     = nullptr;

        // Block until something happens
        BOOL ok = GetQueuedCompletionStatus(
            completionPort_,
            &bytesTransferred,
            &completionKey,
            &pOverlapped,
            INFINITE
        );

        if (!running_.load()) break;

        if (!ok || bytesTransferred == 0) {
            // Re-issue the read for this directory
            if (pOverlapped) {
                std::lock_guard<std::mutex> lock(mutex_);
                for (auto& [path, wd] : watches_) {
                    if (&wd.overlapped == pOverlapped) {
                        issueRead(wd);
                        break;
                    }
                }
            }
            continue;
        }

        // Find which WatchedDir this overlapped belongs to
        std::lock_guard<std::mutex> lock(mutex_);
        for (auto& [path, wd] : watches_) {
            if (&wd.overlapped == pOverlapped) {
                processBuffer(wd);
                issueRead(wd); // re-arm for next event
                break;
            }
        }
    }
}

// ── Process the change notification buffer ────────────────────

void FileWatcher::processBuffer(WatchedDir& dir) {
    const BYTE* ptr = dir.buffer.data();

    while (true) {
        const FILE_NOTIFY_INFORMATION* fni =
            reinterpret_cast<const FILE_NOTIFY_INFORMATION*>(ptr);

        // Extract the wide filename
        std::wstring fileName(fni->FileName,
            fni->FileNameLength / sizeof(WCHAR));

        if (!shouldIgnore(fileName)) {
            FileChangeEvent event;
            event.fileName  = fileName;
            event.filePath  = dir.path + L"\\" + fileName;
            event.fileSize  = getFileSize(event.filePath);
            GetSystemTimeAsFileTime(&event.timestamp);

            switch (fni->Action) {
                case FILE_ACTION_ADDED:
                    event.changeType = ChangeType::CREATED;  break;
                case FILE_ACTION_MODIFIED:
                    event.changeType = ChangeType::MODIFIED; break;
                case FILE_ACTION_REMOVED:
                    event.changeType = ChangeType::DELETED;  break;
                case FILE_ACTION_RENAMED_OLD_NAME:
                    event.changeType = ChangeType::RENAMED_FROM; break;
                case FILE_ACTION_RENAMED_NEW_NAME:
                    event.changeType = ChangeType::RENAMED_TO;   break;
                default:
                    event.changeType = ChangeType::MODIFIED; break;
            }

            // Fire the callback
            if (callback_) {
                callback_(event);
            }
        }

        if (fni->NextEntryOffset == 0) break;
        ptr += fni->NextEntryOffset;
    }
}

// ── Issue an async ReadDirectoryChangesW ──────────────────────

void FileWatcher::issueRead(WatchedDir& dir) {
    DWORD notifyFilter =
        FILE_NOTIFY_CHANGE_FILE_NAME  |
        FILE_NOTIFY_CHANGE_DIR_NAME   |
        FILE_NOTIFY_CHANGE_SIZE       |
        FILE_NOTIFY_CHANGE_LAST_WRITE |
        FILE_NOTIFY_CHANGE_CREATION;

    ZeroMemory(&dir.overlapped, sizeof(OVERLAPPED));

    BOOL ok = ReadDirectoryChangesW(
        dir.dirHandle,
        dir.buffer.data(),
        static_cast<DWORD>(dir.buffer.size()),
        dir.watchSubtree ? TRUE : FALSE,  // watch subtree
        notifyFilter,
        nullptr,
        &dir.overlapped,
        nullptr
    );

    if (!ok && running_.load()) {
        std::wcerr << L"[FolderGuard] ReadDirectoryChangesW failed for: "
                   << dir.path << L" Error: " << GetLastError() << std::endl;
    }
}

// ── Helpers ───────────────────────────────────────────────────

bool FileWatcher::shouldIgnore(const std::wstring& fileName) const {
    // Ignore temp files and system files
    if (fileName.empty()) return true;
    if (fileName[0] == L'~') return true;

    std::wstring lower = fileName;
    std::transform(lower.begin(), lower.end(), lower.begin(), ::towlower);

    for (const auto& ext : excludedExts_) {
        if (lower.size() >= ext.size() &&
            lower.compare(lower.size() - ext.size(), ext.size(), ext) == 0) {
            return true;
        }
    }
    return false;
}

void FileWatcher::setExcludedExtensions(const std::vector<std::wstring>& exts) {
    std::lock_guard<std::mutex> lock(mutex_);
    excludedExts_ = exts;
}

size_t FileWatcher::watchedCount() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return watches_.size();
}

ULONGLONG FileWatcher::getFileSize(const std::wstring& path) const {
    WIN32_FILE_ATTRIBUTE_DATA info;
    if (GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &info)) {
        ULARGE_INTEGER size;
        size.LowPart  = info.nFileSizeLow;
        size.HighPart = info.nFileSizeHigh;
        return size.QuadPart;
    }
    return 0;
}
