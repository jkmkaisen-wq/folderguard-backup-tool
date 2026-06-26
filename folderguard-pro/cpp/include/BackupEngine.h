#pragma once
// ═══════════════════════════════════════════════════════════════
//  BackupEngine.h  —  FolderGuard Pro
//  Multi-threaded file copy engine with versioning & compression
// ═══════════════════════════════════════════════════════════════
#ifndef BACKUPENGINE_H
#define BACKUPENGINE_H

#include <windows.h>
#include <string>
#include <vector>
#include <queue>
#include <thread>
#include <mutex>
#include <condition_variable>
#include <atomic>
#include <functional>

struct BackupTask {
    std::wstring sourcePath;
    std::wstring destRootPath;
    std::wstring watchRootPath;
    bool         compress;
    int          maxVersions;
};

struct BackupResult {
    std::wstring sourcePath;
    std::wstring destPath;
    bool         success;
    std::wstring errorMsg;
    ULONGLONG    bytesCopied;
    double       compressionRatio;
};

using BackupResultCallback = std::function<void(const BackupResult&)>;

// ═══════════════════════════════════════════════════════════════
class BackupEngine {
public:
    explicit BackupEngine(int threadCount = 4);
    ~BackupEngine();

    // Submit a file for backup (non-blocking)
    void submitBackup(const BackupTask& task);

    // Start/stop the worker thread pool
    void start();
    void stop();

    // Set callback fired when each backup completes
    void setResultCallback(BackupResultCallback cb) { resultCallback_ = cb; }

    // Stats
    ULONGLONG totalBytesCopied() const { return totalBytes_.load(); }
    int       totalFilesBackedUp() const { return totalFiles_.load(); }
    int       totalFailures() const { return totalFails_.load(); }

private:
    void   workerThread();
    bool   copyFileVersioned(const BackupTask& task, BackupResult& result);
    bool   compressFile(const std::wstring& src, const std::wstring& destZip);
    void   cleanOldVersions(const std::wstring& dir,
                             const std::wstring& baseName,
                             const std::wstring& ext,
                             int maxVersions);
    std::wstring buildDestPath(const BackupTask& task,
                                const std::wstring& timestamp,
                                bool compressed) const;
    std::wstring makeTimestamp() const;
    std::wstring getBaseName(const std::wstring& fileName) const;
    std::wstring getExtension(const std::wstring& fileName) const;
    bool         isAlreadyCompressed(const std::wstring& ext) const;
    bool         ensureDirectory(const std::wstring& path) const;

    std::vector<std::thread>    workers_;
    std::queue<BackupTask>      taskQueue_;
    std::mutex                  queueMutex_;
    std::condition_variable     queueCv_;
    std::atomic<bool>           running_{false};
    BackupResultCallback        resultCallback_;
    int                         threadCount_;

    std::atomic<ULONGLONG>      totalBytes_{0};
    std::atomic<int>            totalFiles_{0};
    std::atomic<int>            totalFails_{0};
};

#endif
