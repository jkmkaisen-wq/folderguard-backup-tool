#pragma once
// ═══════════════════════════════════════════════════════════
//  FolderGuard Pro — FileHasher.h / FileHasher.cpp
//  SHA-256 hashing to detect REAL file changes
//  (avoids backing up the same content twice)
// ═══════════════════════════════════════════════════════════

#ifndef FILEHASHER_H
#define FILEHASHER_H

#include <string>
#include <vector>
#include <cstdint>
#include <fstream>
#include <sstream>
#include <iomanip>
#include <filesystem>
#include <unordered_map>
#include <mutex>

namespace fs = std::filesystem;

// ── SHA-256 implementation ───────────────────────────────────
class SHA256 {
public:
    SHA256();
    void update(const uint8_t* data, size_t length);
    void update(const std::string& data);
    std::string digest();

private:
    void transform(const uint8_t* chunk);
    static uint32_t rotr(uint32_t x, uint32_t n);
    static uint32_t choose(uint32_t e, uint32_t f, uint32_t g);
    static uint32_t majority(uint32_t a, uint32_t b, uint32_t c);
    static uint32_t sig0(uint32_t x);
    static uint32_t sig1(uint32_t x);

    uint8_t  data_[64]   = {};
    uint32_t state_[8]   = {};
    uint64_t bitCount_   = 0;
    uint32_t dataLen_    = 0;

    static const uint32_t K[64];
};

// ── File Hasher ───────────────────────────────────────────────
class FileHasher {
public:
    // Compute SHA-256 of a file
    static std::string hashFile(const std::wstring& filePath);
    static std::string hashFile(const std::string& filePath);

    // Check if file hash has changed since last check
    bool hasChanged(const std::wstring& filePath);

    // Update stored hash for a file
    void updateHash(const std::wstring& filePath);

    // Remove a file from the hash cache
    void removeHash(const std::wstring& filePath);

    // Get stored hash (empty string if not seen before)
    std::string getStoredHash(const std::wstring& filePath);

private:
    std::unordered_map<std::wstring, std::string> hashCache_;
    std::mutex cacheMutex_;
};

#endif // FILEHASHER_H
