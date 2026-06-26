// ═══════════════════════════════════════════════════════════════
//  WinUtils.cpp  —  FolderGuard Pro
//  Windows registry, paths, notifications, and utility functions
// ═══════════════════════════════════════════════════════════════

#include "../include/WinUtils.h"
#include <shlobj.h>
#include <shlwapi.h>
#include <codecvt>
#include <locale>
#include <sstream>
#include <iomanip>
#include <algorithm>
#include <iostream>

#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "shlwapi.lib")

// ── Add app to Windows startup (HKCU — no admin needed) ──────

bool WinUtils::addToStartup(const std::wstring& appName,
                              const std::wstring& exePath) {
    HKEY hKey;
    LONG result = RegOpenKeyExW(
        HKEY_CURRENT_USER,
        L"Software\\Microsoft\\Windows\\CurrentVersion\\Run",
        0, KEY_SET_VALUE, &hKey
    );

    if (result != ERROR_SUCCESS) return false;

    std::wstring command = L"\"" + exePath + L"\"";
    result = RegSetValueExW(
        hKey,
        appName.c_str(),
        0, REG_SZ,
        reinterpret_cast<const BYTE*>(command.c_str()),
        static_cast<DWORD>((command.size() + 1) * sizeof(wchar_t))
    );

    RegCloseKey(hKey);
    bool ok = (result == ERROR_SUCCESS);
    if (ok) std::wcout << L"[WinUtils] Added to startup: " << appName << std::endl;
    return ok;
}

// ── Remove from startup ───────────────────────────────────────

bool WinUtils::removeFromStartup(const std::wstring& appName) {
    HKEY hKey;
    LONG result = RegOpenKeyExW(
        HKEY_CURRENT_USER,
        L"Software\\Microsoft\\Windows\\CurrentVersion\\Run",
        0, KEY_SET_VALUE, &hKey
    );
    if (result != ERROR_SUCCESS) return false;
    result = RegDeleteValueW(hKey, appName.c_str());
    RegCloseKey(hKey);
    return result == ERROR_SUCCESS;
}

// ── Check if in startup ───────────────────────────────────────

bool WinUtils::isInStartup(const std::wstring& appName) {
    HKEY hKey;
    LONG result = RegOpenKeyExW(
        HKEY_CURRENT_USER,
        L"Software\\Microsoft\\Windows\\CurrentVersion\\Run",
        0, KEY_QUERY_VALUE, &hKey
    );
    if (result != ERROR_SUCCESS) return false;
    result = RegQueryValueExW(hKey, appName.c_str(),
                               nullptr, nullptr, nullptr, nullptr);
    RegCloseKey(hKey);
    return result == ERROR_SUCCESS;
}

// ── Windows balloon / toast notification ─────────────────────

void WinUtils::showNotification(const std::wstring& title,
                                  const std::wstring& message) {
    // Uses PowerShell to show a Windows 10/11 toast notification
    std::wstring script =
        L"Add-Type -AssemblyName System.Windows.Forms;"
        L"$notify = New-Object System.Windows.Forms.NotifyIcon;"
        L"$notify.Icon = [System.Drawing.SystemIcons]::Information;"
        L"$notify.Visible = $true;"
        L"$notify.ShowBalloonTip(3000, '" + title + L"', '" + message + L"', "
        L"[System.Windows.Forms.ToolTipIcon]::Info);"
        L"Start-Sleep -Milliseconds 3500;"
        L"$notify.Dispose()";

    std::wstring cmd = L"powershell -WindowStyle Hidden -Command \"" + script + L"\"";
    _wsystem(cmd.c_str());
}

// ── Get AppData path ──────────────────────────────────────────

std::wstring WinUtils::getAppDataPath() {
    wchar_t path[MAX_PATH];
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_APPDATA,
                                    nullptr, 0, path))) {
        return std::wstring(path) + L"\\FolderGuard";
    }
    return L"";
}

// ── Get home directory ────────────────────────────────────────

std::wstring WinUtils::getHomePath() {
    wchar_t path[MAX_PATH];
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_PROFILE,
                                    nullptr, 0, path))) {
        return std::wstring(path);
    }
    return L"C:\\Users\\Default";
}

// ── Get current EXE path ──────────────────────────────────────

std::wstring WinUtils::getCurrentExePath() {
    wchar_t path[MAX_PATH];
    GetModuleFileNameW(nullptr, path, MAX_PATH);
    return std::wstring(path);
}

// ── Create directories recursively ───────────────────────────

bool WinUtils::createDirectories(const std::wstring& path) {
    if (path.empty()) return false;
    // SHCreateDirectoryExW creates all intermediate dirs
    int result = SHCreateDirectoryExW(nullptr, path.c_str(), nullptr);
    return result == ERROR_SUCCESS || result == ERROR_ALREADY_EXISTS;
}

// ── File exists check ─────────────────────────────────────────

bool WinUtils::fileExists(const std::wstring& path) {
    DWORD attrs = GetFileAttributesW(path.c_str());
    return (attrs != INVALID_FILE_ATTRIBUTES &&
            !(attrs & FILE_ATTRIBUTE_DIRECTORY));
}

// ── Get file size ─────────────────────────────────────────────

ULONGLONG WinUtils::getFileSize(const std::wstring& path) {
    WIN32_FILE_ATTRIBUTE_DATA info;
    if (GetFileAttributesExW(path.c_str(),
                              GetFileExInfoStandard, &info)) {
        ULARGE_INTEGER size;
        size.LowPart  = info.nFileSizeLow;
        size.HighPart = info.nFileSizeHigh;
        return size.QuadPart;
    }
    return 0;
}

// ── Get timestamp string ──────────────────────────────────────

std::wstring WinUtils::getTimestamp() {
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

// ── String conversion ─────────────────────────────────────────

std::wstring WinUtils::widen(const std::string& str) {
    if (str.empty()) return L"";
    int size = MultiByteToWideChar(CP_UTF8, 0,
                                    str.c_str(), -1, nullptr, 0);
    std::wstring result(size - 1, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, str.c_str(), -1,
                         &result[0], size);
    return result;
}

std::string WinUtils::narrow(const std::wstring& wstr) {
    if (wstr.empty()) return "";
    int size = WideCharToMultiByte(CP_UTF8, 0,
                                    wstr.c_str(), -1,
                                    nullptr, 0, nullptr, nullptr);
    std::string result(size - 1, '\0');
    WideCharToMultiByte(CP_UTF8, 0, wstr.c_str(), -1,
                         &result[0], size, nullptr, nullptr);
    return result;
}

std::wstring WinUtils::toLower(const std::wstring& str) {
    std::wstring lower = str;
    std::transform(lower.begin(), lower.end(), lower.begin(), ::towlower);
    return lower;
}

bool WinUtils::endsWith(const std::wstring& str,
                         const std::wstring& suffix) {
    if (suffix.size() > str.size()) return false;
    return str.compare(str.size() - suffix.size(),
                        suffix.size(), suffix) == 0;
}

// ── List files in directory matching a pattern ────────────────

std::vector<std::wstring> WinUtils::listFiles(
    const std::wstring& dir, const std::wstring& pattern) {
    std::vector<std::wstring> results;
    std::wstring searchPath = dir + L"\\" + pattern + L"*";

    WIN32_FIND_DATAW fd;
    HANDLE hFind = FindFirstFileW(searchPath.c_str(), &fd);
    if (hFind == INVALID_HANDLE_VALUE) return results;

    do {
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
            results.push_back(dir + L"\\" + fd.cFileName);
        }
    } while (FindNextFileW(hFind, &fd));

    FindClose(hFind);
    return results;
}
