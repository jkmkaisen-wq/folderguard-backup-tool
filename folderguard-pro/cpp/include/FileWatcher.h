#pragma once
// ═══════════════════════════════════════════════════════════════
//  FileWatcher.h  —  FolderGuard Pro
//  Uses Windows ReadDirectoryChangesW for ultra-fast file watching
// ═══════════════════════════════════════════════════════════════
#ifndef FILEWATCHER_H
#define FILEWATCHER_H

#include <windows.h>
#include <string>
#include <vector>
#include <functional>
#include <thread>
#include <atomic>
#include <mutex>
#include <queue>
#include <unordered_map>

enum class ChangeType {
    CREATED, MODIFIED, DELETED, RENAMED_FROM, RENAMED_TO
};

struct FileChangeEvent {
    std::wstring filePath;
    std::wstring fileName;
    ChangeType   changeType;
    FILETIME     timestamp;
    ULONGLONG    fileSize;

    std::string changeTypeStr() const {
        switch (changeType) {
            case ChangeType::CREATED:      return "CREATED";
            case ChangeType::MODIFIED:     return "MODIFIED";
            case ChangeType::DELETED:      return "DELETED";
            case ChangeType::RENAMED_FROM: return "RENAMED_FROM";
            case ChangeType::RENAMED_TO:   return "RENAMED_TO";
            default:                       return "UNKNOWN";
        }
    }
};

using ChangeCallback = std::function<void(const FileChangeEvent&)>;

struct WatchedDir {
    std::wstring      path;
    HANDLE            dirHandle;
    OVERLAPPED        overlapped;
    std::vector<BYTE> buffer;
    bool              watchSubtree;

    WatchedDir() : dirHandle(INVALID_HANDLE_VALUE),
                   buffer(65536), watchSubtree(true) {
        ZeroMemory(&overlapped, sizeof(overlapped));
    }
};

class FileWatcher {
public:
    explicit FileWatcher(ChangeCallback callback);
    ~FileWatcher();

    bool   addWatch(const std::wstring& folderPath, bool watchSubtree = true);
    bool   removeWatch(const std::wstring& folderPath);
    bool   start();
    void   stop();
    bool   isRunning() const { return running_.load(); }
    size_t watchedCount() const;
    void   setExcludedExtensions(const std::vector<std::wstring>& exts);

private:
    void   watchLoop();
    void   processBuffer(WatchedDir& dir);
    bool   shouldIgnore(const std::wstring& fileName) const;
    void   issueRead(WatchedDir& dir);
    ULONGLONG getFileSize(const std::wstring& path) const;

    ChangeCallback                               callback_;
    std::unordered_map<std::wstring, WatchedDir> watches_;
    std::thread                                  watchThread_;
    HANDLE                                       completionPort_;
    std::atomic<bool>                            running_{false};
    mutable std::mutex                           mutex_;
    std::vector<std::wstring>                    excludedExts_;
};

#endif
