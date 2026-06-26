// ═══════════════════════════════════════════════════════════════
//  BackupEngine.cpp  —  FolderGuard Pro
//  Multi-threaded file backup engine using Windows CopyFileExW
//  Supports versioning, ZIP compression, and thread pool
// ═══════════════════════════════════════════════════════════════

#include "../include/BackupEngine.h"
#include "../include/WinUtils.h"
#include <iostream>
#include <algorithm>
#include <sstream>
#include <iomanip>

// Simple ZIP using Windows Shell (no extra libs needed)
#include <shlobj.h>
#include <shlwapi.h>
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "shlwapi.lib")

// ── Constructor / Destructor ──────────────────────────────────

BackupEngine::BackupEngine(int threadCount)
    : threadCount_(threadCount), running_(false) {}

BackupEngine::~BackupEngine() {
    stop();
}

// ── Start the thread pool ─────────────────────────────────────

void BackupEngine::start() {
    if (running_.load()) return;
    running_ = true;

    for (int i = 0; i < threadCount_; i++) {
        workers_.emplace_back(&BackupEngine::workerThread, this);
    }
    std::cout << "[BackupEngine] Started with " << threadCount_
              << " worker threads." << std::endl;
}

// ── Stop the thread pool ──────────────────────────────────────

void BackupEngine::stop() {
    if (!running_.load()) return;
    running_ = false;
    queueCv_.notify_all(); // wake all workers

    for (auto& t : workers_) {
        if (t.joinable()) t.join();
    }
    workers_.clear();
    std::cout << "[BackupEngine] Stopped." << std::endl;
}

// ── Submit a backup task (non-blocking) ──────────────────────

void BackupEngine::submitBackup(const BackupTask& task) {
    {
        std::lock_guard<std::mutex> lock(queueMutex_);
        taskQueue_.push(task);
    }
    queueCv_.notify_one();
}

// ── Worker thread: processes tasks from queue ─────────────────

void BackupEngine::workerThread() {
    while (running_.load()) {
        BackupTask task;
        {
            std::unique_lock<std::mutex> lock(queueMutex_);
            queueCv_.wait(lock, [this] {
                return !taskQueue_.empty() || !running_.load();
            });

            if (!running_.load() && taskQueue_.empty()) break;
            if (taskQueue_.empty()) continue;

            task = taskQueue_.front();
            taskQueue_.pop();
        }

        BackupResult result;
        result.sourcePath = task.sourcePath;
        result.success    = copyFileVersioned(task, result);

        if (result.success) {
            totalFiles_++;
            totalBytes_ += result.bytesCopied;
        } else {
            totalFails_++;
        }

        if (resultCallback_) {
            resultCallback_(result);
        }
    }
}

// ── Core: copy file with timestamp versioning ─────────────────

bool BackupEngine::copyFileVersioned(const BackupTask& task,
                                      BackupResult& result) {
    // Check source exists
    if (!WinUtils::fileExists(task.sourcePath)) {
        result.errorMsg = L"Source file not found";
        return false;
    }

    std::wstring timestamp = makeTimestamp();
    std::wstring fileName  = task.sourcePath.substr(
        task.sourcePath.find_last_of(L"\\/") + 1
    );
    std::wstring baseName  = getBaseName(fileName);
    std::wstring ext       = getExtension(fileName);

    // Build destination directory mirroring source structure
    std::wstring relPath;
    if (!task.watchRootPath.empty() &&
        task.sourcePath.find(task.watchRootPath) == 0) {
        relPath = task.sourcePath.substr(task.watchRootPath.size());
        // Remove the filename — just keep directory part
        size_t lastSlash = relPath.find_last_of(L"\\/");
        if (lastSlash != std::wstring::npos) {
            relPath = relPath.substr(0, lastSlash);
        } else {
            relPath.clear();
        }
    }

    // Get watch root folder name for organizing backups
    std::wstring watchFolderName = task.watchRootPath;
    size_t last = watchFolderName.find_last_of(L"\\/");
    if (last != std::wstring::npos) {
        watchFolderName = watchFolderName.substr(last + 1);
    }

    std::wstring destDir = task.destRootPath + L"\\" +
                           watchFolderName + relPath;

    if (!WinUtils::createDirectories(destDir)) {
        result.errorMsg = L"Cannot create destination directory";
        return false;
    }

    bool shouldCompress = task.compress && !isAlreadyCompressed(ext);
    std::wstring versionedName = baseName + L"_" + timestamp + ext;

    std::wstring destPath;
    if (shouldCompress) {
        destPath = destDir + L"\\" + versionedName + L".zip";
        if (!compressFile(task.sourcePath, destPath)) {
            // Fallback to plain copy if compression fails
            destPath = destDir + L"\\" + versionedName;
            shouldCompress = false;
        }
    }

    if (!shouldCompress) {
        destPath = destDir + L"\\" + versionedName;

        // Use CopyFileExW for progress-aware copy
        BOOL ok = CopyFileExW(
            task.sourcePath.c_str(),
            destPath.c_str(),
            nullptr, nullptr, nullptr,
            COPY_FILE_FAIL_IF_EXISTS
        );

        if (!ok && GetLastError() == ERROR_FILE_EXISTS) {
            // Add milliseconds to make unique
            SYSTEMTIME st;
            GetLocalTime(&st);
            std::wostringstream oss;
            oss << baseName << L"_" << timestamp
                << std::setw(3) << std::setfill(L'0') << st.wMilliseconds
                << ext;
            destPath = destDir + L"\\" + oss.str();
            ok = CopyFileExW(task.sourcePath.c_str(),
                             destPath.c_str(),
                             nullptr, nullptr, nullptr, 0);
        }

        if (!ok) {
            result.errorMsg = L"CopyFileExW failed, error: " +
                              std::to_wstring(GetLastError());
            return false;
        }
    }

    result.destPath    = destPath;
    result.bytesCopied = WinUtils::getFileSize(destPath);

    if (shouldCompress) {
        ULONGLONG srcSize = WinUtils::getFileSize(task.sourcePath);
        result.compressionRatio = srcSize > 0 ?
            (1.0 - (double)result.bytesCopied / srcSize) * 100.0 : 0.0;
    }

    // Clean up old versions
    cleanOldVersions(destDir, baseName, ext, task.maxVersions);

    std::wcout << L"[BackupEngine] ✓ " << fileName
               << L" → " << destPath << std::endl;
    return true;
}

// ── Compress a file into a ZIP using Windows Shell ───────────

bool BackupEngine::compressFile(const std::wstring& src,
                                 const std::wstring& destZip) {
    // Create an empty ZIP file
    // A valid empty ZIP has the end-of-central-directory signature
    BYTE emptyZip[] = { 0x50, 0x4B, 0x05, 0x06,
                        0x00, 0x00, 0x00, 0x00,
                        0x00, 0x00, 0x00, 0x00,
                        0x00, 0x00, 0x00, 0x00,
                        0x00, 0x00, 0x00, 0x00,
                        0x00, 0x00 };

    HANDLE hZip = CreateFileW(destZip.c_str(),
        GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
        FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hZip == INVALID_HANDLE_VALUE) return false;

    DWORD written;
    WriteFile(hZip, emptyZip, sizeof(emptyZip), &written, nullptr);
    CloseHandle(hZip);

    // Use Shell namespace to copy file into ZIP
    IShellDispatch* pShell = nullptr;
    CoInitialize(nullptr);

    HRESULT hr = CoCreateInstance(CLSID_Shell, nullptr,
        CLSCTX_INPROC_SERVER, IID_IShellDispatch,
        reinterpret_cast<void**>(&pShell));

    if (FAILED(hr) || !pShell) {
        DeleteFileW(destZip.c_str());
        CoUninitialize();
        return false;
    }

    VARIANT vZip, vFile, vOpts;
    VariantInit(&vZip);
    VariantInit(&vFile);
    VariantInit(&vOpts);

    vZip.vt      = VT_BSTR;
    vZip.bstrVal = SysAllocString(destZip.c_str());
    vFile.vt     = VT_BSTR;
    vFile.bstrVal = SysAllocString(src.c_str());
    vOpts.vt     = VT_I4;
    vOpts.lVal   = FOF_NO_UI;

    Folder* pZipFolder = nullptr;
    pShell->NameSpace(vZip, &pZipFolder);

    bool success = false;
    if (pZipFolder) {
        // Small delay to let ZIP file be recognized
        Sleep(200);
        FolderItems* pItems = nullptr;
        pZipFolder->QueryInterface(IID_FolderItems,
            reinterpret_cast<void**>(&pItems));
        hr = pZipFolder->CopyHere(vFile, vOpts);
        success = SUCCEEDED(hr);
        Sleep(500); // Wait for copy to complete
        if (pItems) pItems->Release();
        pZipFolder->Release();
    }

    SysFreeString(vZip.bstrVal);
    SysFreeString(vFile.bstrVal);
    pShell->Release();
    CoUninitialize();

    if (!success) {
        DeleteFileW(destZip.c_str());
    }
    return success;
}

// ── Clean old versions — keep last N ─────────────────────────

void BackupEngine::cleanOldVersions(const std::wstring& dir,
                                     const std::wstring& baseName,
                                     const std::wstring& ext,
                                     int maxVersions) {
    std::wstring pattern = dir + L"\\" + baseName + L"_*" + ext + L"*";
    std::vector<std::wstring> files = WinUtils::listFiles(dir, baseName + L"_*");

    if ((int)files.size() <= maxVersions) return;

    // Sort ascending (oldest first — timestamp in name)
    std::sort(files.begin(), files.end());

    int toDelete = (int)files.size() - maxVersions;
    for (int i = 0; i < toDelete; i++) {
        DeleteFileW(files[i].c_str());
        std::wcout << L"[BackupEngine] Cleaned old version: "
                   << files[i] << std::endl;
    }
}

// ── Helpers ───────────────────────────────────────────────────

std::wstring BackupEngine::makeTimestamp() const {
    SYSTEMTIME st;
    GetLocalTime(&st);
    std::wostringstream oss;
    oss << std::setw(4) << std::setfill(L'0') << st.wYear
        << std::setw(2) << std::setfill(L'0') << st.wMonth
        << std::setw(2) << std::setfill(L'0') << st.wDay
        << L"_"
        << std::setw(2) << std::setfill(L'0') << st.wHour
        << std::setw(2) << std::setfill(L'0') << st.wMinute
        << std::setw(2) << std::setfill(L'0') << st.wSecond;
    return oss.str();
}

std::wstring BackupEngine::getBaseName(const std::wstring& f) const {
    size_t dot = f.find_last_of(L'.');
    return dot != std::wstring::npos ? f.substr(0, dot) : f;
}

std::wstring BackupEngine::getExtension(const std::wstring& f) const {
    size_t dot = f.find_last_of(L'.');
    return dot != std::wstring::npos ? f.substr(dot) : L"";
}

bool BackupEngine::isAlreadyCompressed(const std::wstring& ext) const {
    std::wstring lower = ext;
    std::transform(lower.begin(), lower.end(), lower.begin(), ::towlower);
    static const std::vector<std::wstring> compressed = {
        L".zip", L".gz", L".rar", L".7z", L".bz2",
        L".jpg", L".jpeg", L".png", L".gif",
        L".mp4", L".mp3", L".avi", L".mkv"
    };
    for (auto& c : compressed) if (lower == c) return true;
    return false;
}

bool BackupEngine::ensureDirectory(const std::wstring& path) const {
    return WinUtils::createDirectories(path);
}
