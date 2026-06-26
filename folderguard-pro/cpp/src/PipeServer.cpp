// ═══════════════════════════════════════════════════════════
//  FolderGuard Pro — PipeServer.h / PipeServer.cpp
//  Named Pipe IPC — C++ sends file events to Java via pipe
//  Java reads events from the pipe and performs backup logic
// ═══════════════════════════════════════════════════════════

#ifndef PIPESERVER_H
#define PIPESERVER_H

#ifdef _WIN32
    #define WIN32_LEAN_AND_MEAN
    #include <windows.h>
#endif

#include <string>
#include <functional>
#include <thread>
#include <atomic>
#include <queue>
#include <mutex>
#include <condition_variable>

// Pipe name — Java and C++ must use the same name
static const wchar_t* PIPE_NAME = L"\\\\.\\pipe\\FolderGuardPipe";

// ── Message sent from C++ to Java ────────────────────────────
// Format: "EVENT|TYPE|FILEPATH|TIMESTAMP\n"
// Example: "EVENT|MODIFIED|C:\Users\X\doc.txt|1718000000000\n"

class PipeServer {
public:
    using MessageHandler = std::function<void(const std::string&)>;

    PipeServer();
    ~PipeServer();

    // Start the named pipe server
    bool start();

    // Stop the server
    void stop();

    // Send a message to Java (queued and sent async)
    void sendEvent(const std::string& eventLine);

    // Set handler for messages received FROM Java
    void setMessageHandler(MessageHandler handler);

    bool isRunning() const { return running_; }

private:
    void serverLoop();
    void writeLoop(HANDLE pipe);
    void readLoop(HANDLE pipe);

    HANDLE              pipeHandle_ = INVALID_HANDLE_VALUE;
    std::thread         serverThread_;
    std::atomic<bool>   running_    = false;

    std::queue<std::string>     outQueue_;
    std::mutex                  queueMutex_;
    std::condition_variable     queueCV_;

    MessageHandler      messageHandler_;
};

#endif // PIPESERVER_H


// ════════════════════════════════════════════════════════════
//  IMPLEMENTATION
// ════════════════════════════════════════════════════════════

#include <iostream>
#include <sstream>

PipeServer::PipeServer() {}

PipeServer::~PipeServer() {
    stop();
}

bool PipeServer::start() {
    running_ = true;
    serverThread_ = std::thread(&PipeServer::serverLoop, this);
    std::cout << "[PipeServer] Named pipe server started: "
              << "\\\\.\\pipe\\FolderGuardPipe" << std::endl;
    return true;
}

void PipeServer::stop() {
    running_ = false;
    queueCV_.notify_all();

    if (pipeHandle_ != INVALID_HANDLE_VALUE) {
        DisconnectNamedPipe(pipeHandle_);
        CloseHandle(pipeHandle_);
        pipeHandle_ = INVALID_HANDLE_VALUE;
    }

    if (serverThread_.joinable()) serverThread_.join();
    std::cout << "[PipeServer] Stopped." << std::endl;
}

void PipeServer::sendEvent(const std::string& eventLine) {
    {
        std::lock_guard<std::mutex> lock(queueMutex_);
        outQueue_.push(eventLine + "\n");
    }
    queueCV_.notify_one();
}

void PipeServer::setMessageHandler(MessageHandler handler) {
    messageHandler_ = handler;
}

void PipeServer::serverLoop() {
    while (running_) {
        // Create the named pipe
        pipeHandle_ = CreateNamedPipeW(
            PIPE_NAME,
            PIPE_ACCESS_DUPLEX,
            PIPE_TYPE_MESSAGE | PIPE_READMODE_MESSAGE | PIPE_WAIT,
            1,          // max instances
            65536,      // out buffer
            65536,      // in buffer
            0,          // default timeout
            nullptr
        );

        if (pipeHandle_ == INVALID_HANDLE_VALUE) {
            std::cerr << "[PipeServer] CreateNamedPipe failed: "
                      << GetLastError() << std::endl;
            Sleep(1000);
            continue;
        }

        std::cout << "[PipeServer] Waiting for Java client to connect..." << std::endl;

        // Wait for Java to connect
        BOOL connected = ConnectNamedPipe(pipeHandle_, nullptr)
            ? TRUE
            : (GetLastError() == ERROR_PIPE_CONNECTED);

        if (!connected || !running_) {
            CloseHandle(pipeHandle_);
            pipeHandle_ = INVALID_HANDLE_VALUE;
            continue;
        }

        std::cout << "[PipeServer] Java client connected!" << std::endl;

        // Launch write thread (C++ → Java)
        std::thread writer(&PipeServer::writeLoop, this, pipeHandle_);

        // Read loop (Java → C++) on this thread
        readLoop(pipeHandle_);

        writer.join();

        DisconnectNamedPipe(pipeHandle_);
        CloseHandle(pipeHandle_);
        pipeHandle_ = INVALID_HANDLE_VALUE;

        std::cout << "[PipeServer] Client disconnected. Waiting for reconnect..." << std::endl;
    }
}

void PipeServer::writeLoop(HANDLE pipe) {
    while (running_) {
        std::unique_lock<std::mutex> lock(queueMutex_);
        queueCV_.wait(lock, [this] {
            return !outQueue_.empty() || !running_;
        });

        if (!running_) break;

        while (!outQueue_.empty()) {
            std::string msg = outQueue_.front();
            outQueue_.pop();
            lock.unlock();

            DWORD written;
            BOOL ok = WriteFile(pipe, msg.c_str(),
                static_cast<DWORD>(msg.size()), &written, nullptr);
            if (!ok) {
                // Client disconnected
                return;
            }

            lock.lock();
        }
    }
}

void PipeServer::readLoop(HANDLE pipe) {
    char buffer[4096];
    DWORD bytesRead;

    while (running_) {
        BOOL ok = ReadFile(pipe, buffer, sizeof(buffer) - 1, &bytesRead, nullptr);
        if (!ok || bytesRead == 0) break;

        buffer[bytesRead] = '\0';
        std::string msg(buffer, bytesRead);

        if (messageHandler_) {
            messageHandler_(msg);
        }
    }
}
