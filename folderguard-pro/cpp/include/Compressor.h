#pragma once
// ═══════════════════════════════════════════════════════════
//  FolderGuard Pro — Compressor.h / Compressor.cpp
//  Fast file compression using zlib (deflate algorithm)
//  Writes standard ZIP format readable by Windows Explorer
// ═══════════════════════════════════════════════════════════

#ifndef COMPRESSOR_H
#define COMPRESSOR_H

#include <string>
#include <vector>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <cstring>
#include <ctime>

// ── Minimal ZIP structures ────────────────────────────────────
#pragma pack(push, 1)

struct ZipLocalHeader {
    uint32_t signature   = 0x04034b50; // PK\3\4
    uint16_t version     = 20;
    uint16_t flags       = 0;
    uint16_t compression = 0;          // 0 = stored, 8 = deflated
    uint16_t modTime;
    uint16_t modDate;
    uint32_t crc32       = 0;
    uint32_t compSize    = 0;
    uint32_t uncompSize  = 0;
    uint16_t nameLen     = 0;
    uint16_t extraLen    = 0;
};

struct ZipCentralDir {
    uint32_t signature   = 0x02014b50; // PK\1\2
    uint16_t versionMade = 20;
    uint16_t versionNeed = 20;
    uint16_t flags       = 0;
    uint16_t compression = 0;
    uint16_t modTime;
    uint16_t modDate;
    uint32_t crc32       = 0;
    uint32_t compSize    = 0;
    uint32_t uncompSize  = 0;
    uint16_t nameLen     = 0;
    uint16_t extraLen    = 0;
    uint16_t commentLen  = 0;
    uint16_t diskStart   = 0;
    uint16_t intAttrib   = 0;
    uint32_t extAttrib   = 0;
    uint32_t localOffset = 0;
};

struct ZipEndRecord {
    uint32_t signature   = 0x06054b50; // PK\5\6
    uint16_t diskNum     = 0;
    uint16_t centralDisk = 0;
    uint16_t entriesThis = 1;
    uint16_t entriesTotal= 1;
    uint32_t centralSize = 0;
    uint32_t centralOffset = 0;
    uint16_t commentLen  = 0;
};

#pragma pack(pop)

// ── CRC-32 table ──────────────────────────────────────────────
class CRC32 {
public:
    static uint32_t compute(const uint8_t* data, size_t length);
private:
    static const uint32_t TABLE[256];
    static uint32_t makeTable();
};

// ═══════════════════════════════════════════════════════════
//  Compressor Class
// ═══════════════════════════════════════════════════════════
class Compressor {
public:
    struct Result {
        bool        success    = false;
        std::string outputPath;
        uint64_t    originalSize  = 0;
        uint64_t    compressedSize = 0;
        double      ratio         = 0.0;
        std::string error;
    };

    // Compress a single file into a ZIP archive
    static Result compressFile(
        const std::string& inputPath,
        const std::string& outputPath
    );

    // Decompress a ZIP file
    static Result decompressFile(
        const std::string& zipPath,
        const std::string& outputDir
    );

    // Get compression ratio as percentage
    static double compressionRatio(uint64_t original, uint64_t compressed) {
        if (original == 0) return 0.0;
        return (1.0 - (double)compressed / original) * 100.0;
    }

    // Human-readable file size
    static std::string formatBytes(uint64_t bytes);
};

#endif // COMPRESSOR_H
