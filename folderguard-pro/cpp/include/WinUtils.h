#pragma once
// ═══════════════════════════════════════════════════════════════
//  WinUtils.h  —  FolderGuard Pro
//  Windows registry, startup, notifications, and helpers
// ═══════════════════════════════════════════════════════════════
#ifndef WINUTILS_H
#define WINUTILS_H

#include <windows.h>
#include <string>
#include <vector>

class WinUtils {
public:
    // ── Registry startup ──────────────────────────────────────
    static bool addToStartup(const std::wstring& appName,
                              const std::wstring& exePath);
    static bool removeFromStartup(const std::wstring& appName);
    static bool isInStartup(const std::wstring& appName);

    // ── Windows Toast Notification ────────────────────────────
    static void showNotification(const std::wstring& title,
                                  const std::wstring& message);

    // ── File/path helpers ─────────────────────────────────────
    static std::wstring getAppDataPath();
    static std::wstring getHomePath();
    static std::wstring getCurrentExePath();
    static bool         createDirectories(const std::wstring& path);
    static bool         fileExists(const std::wstring& path);
    static ULONGLONG    getFileSize(const std::wstring& path);
    static std::wstring getTimestamp();
    static std::wstring widen(const std::string& str);
    static std::string  narrow(const std::wstring& wstr);

    // ── String helpers ────────────────────────────────────────
    static std::wstring toLower(const std::wstring& str);
    static std::vector<std::wstring> listFiles(const std::wstring& dir,
                                                const std::wstring& pattern);
    static bool endsWith(const std::wstring& str, const std::wstring& suffix);

    // ── Prevent copy ──────────────────────────────────────────
    WinUtils() = delete;
};

#endif
