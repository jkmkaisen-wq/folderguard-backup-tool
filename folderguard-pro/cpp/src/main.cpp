// ═══════════════════════════════════════════════════════════
//  FolderGuard Pro — main.cpp
//  C++ Watcher Process Entry Point
//  This runs as a background process started by Java
//  Watches folders using Windows API and sends events
//  to Java via Named Pipe
// ═══════════════════════════════════════════════════════════

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "FileWatcher.h"
#include "FileHasher.h"
#include "Compressor.h"
#include "PipeServer.cpp"  // inline for simplicity

#include <iostream>
#include <fstream>
#include <string>
#include <vector>
#include <sstream>
#include <filesystem>
#include <chrono>
#include <algorithm>
#include <signal.h>

namespace fs = std::filesystem;

// ── Global instances ─────────────────────────────────────────
static FileWatcher  g_watcher;
static FileHasher   g_hasher;
static PipeServer   g_pipe;
static std::atomic<bool> g_running = true;

// ── Config file path (written by Java) ───────────────────────
static const std::string CONFIG_PATH = [] {
    char* appdata = getenv("APPDATA");
    return std::string(appdata ? appdata : ".") +
           "\\FolderGuard\\watch_config.txt";
}();

// ── Log file ─────────────────────────────────────────────────
static std::ofstream g_log;

void log(const std::string& msg) {
    auto now = std::chrono::system_clock::now();
    auto t   = std::chrono::system_clock::to_time_t(now);
    char buf[32];
    strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M:%S", localtime(&t));
    std::string line = std::string("[") + buf + "] " + msg;
    std::cout << line << std::endl;
    if (g_log.is_open()) g_log << line << "\n" << std::flush;
}

// ── Ignored extensions ────────────────────────────────────────
static const std::vector<std::string> IGNORED_EXTS = {
    ".tmp", ".temp", ".log", ".lock", ".lnk", "~$"
};

bool shouldIgnore(const std::wstring& filePath) {
    std::string path(filePath.begin(), filePath.end());
    std::string lower = path;
    std::transform(lower.begin(), lower.end(), lower.begin(), ::tolower);

    for (auto& ext : IGNORED_EXTS) {
        if (lower.size() >= ext.size() &&
            lower.substr(lower.size() - ext.size()) == ext) {
            return true;
        }
    }
    // Skip hidden files (starting with .)
    std::string name = fs::path(path).filename().string();
    if (!name.empty() && name[0] == '.') return true;

    return false;
}

// ── Format file event as pipe message ────────────────────────
std::string formatEvent(const FileEvent& evt) {
    std::string path(evt.filePath.begin(), evt.filePath.end());
    std::string root(evt.watchRoot.begin(), evt.watchRoot.end());
    std::ostringstream oss;
    oss << "EVENT|"
        << evt.typeAsString() << "|"
        << path << "|"
        << evt.timestamp << "|"
        << root;
    return oss.str();
}

// ── Handle incoming messages from Java ────────────────────────
// Java sends commands like: "ADD_WATCH|C:\Users\X\Documents"
void handleJavaMessage(const std::string& msg) {
    log("Received from Java: " + msg);

    if (msg.substr(0, 9) == "ADD_WATCH") {
        std::string path = msg.substr(10);
        // Trim whitespace/newlines
        path.erase(std::find_if(path.rbegin(), path.rend(),
            [](unsigned char c){ return !std::isspace(c); }).base(), path.end());

        std::wstring wpath(path.begin(), path.end());
        g_watcher.addWatch(wpath, [](const FileEvent& evt) {
            if (shouldIgnore(evt.filePath)) return;
            if (evt.type == FileEventType::MODIFIED || evt.type == FileEventType::CREATED) {
                // Only send if content actually changed (hash check)
                if (!g_hasher.hasChanged(evt.filePath)) return;
                g_hasher.updateHash(evt.filePath);
            }
            std::string msg = formatEvent(evt);
            g_pipe.sendEvent(msg);
            log("Event sent: " + msg);
        });
        g_pipe.sendEvent("ACK|WATCH_ADDED|" + path);

    } else if (msg.substr(0, 12) == "REMOVE_WATCH") {
        std::string path = msg.substr(13);
        path.erase(std::find_if(path.rbegin(), path.rend(),
            [](unsigned char c){ return !std::isspace(c); }).base(), path.end());
        std::wstring wpath(path.begin(), path.end());
        g_watcher.removeWatch(wpath);
        g_pipe.sendEvent("ACK|WATCH_REMOVED|" + path);

    } else if (msg.substr(0, 4) == "PING") {
        g_pipe.sendEvent("PONG|" + std::to_string(g_watcher.getWatchCount()));

    } else if (msg.substr(0, 4) == "STOP") {
        log("Stop command received from Java.");
        g_running = false;
    }
}

// ── Read initial watch folders from config file ───────────────
std::vector<std::string> readConfig() {
    std::vector<std::string> folders;
    std::ifstream f(CONFIG_PATH);
    if (!f.is_open()) return folders;
    std::string line;
    while (std::getline(f, line)) {
        if (!line.empty() && line[0] != '#') {
            folders.push_back(line);
        }
    }
    return folders;
}

// ── Signal handler ───────────────────────────────────────────
void onSignal(int) {
    g_running = false;
}

// ── Main ─────────────────────────────────────────────────────
int main(int argc, char* argv[]) {
    // Open log
    std::string appdata = getenv("APPDATA") ? getenv("APPDATA") : ".";
    fs::create_directories(appdata + "\\FolderGuard");
    g_log.open(appdata + "\\FolderGuard\\watcher.log", std::ios::app);

    log("════════════════════════════════════");
    log("  FolderGuard Watcher Process v1.0  ");
    log("════════════════════════════════════");

    signal(SIGINT,  onSignal);
    signal(SIGTERM, onSignal);

    // Start named pipe server
    g_pipe.setMessageHandler(handleJavaMessage);
    g_pipe.start();

    // Load initial watch folders from config
    auto folders = readConfig();
    for (auto& folder : folders) {
        log("Loading watch folder: " + folder);
        std::wstring wfolder(folder.begin(), folder.end());
        g_watcher.addWatch(wfolder, [](const FileEvent& evt) {
            if (shouldIgnore(evt.filePath)) return;
            if (evt.type == FileEventType::MODIFIED || evt.type == FileEventType::CREATED) {
                if (!g_hasher.hasChanged(evt.filePath)) return;
                g_hasher.updateHash(evt.filePath);
            }
            std::string msg = formatEvent(evt);
            g_pipe.sendEvent(msg);
            log("Event: " + msg);
        });
    }

    log("Watching " + std::to_string(g_watcher.getWatchCount()) +
        " director(ies). Waiting for events...");

    // Keep running until told to stop
    while (g_running) {
        Sleep(500);
    }

    log("Shutting down...");
    g_watcher.stopAll();
    g_pipe.stop();
    log("FolderGuard watcher stopped cleanly.");
    return 0;
}
