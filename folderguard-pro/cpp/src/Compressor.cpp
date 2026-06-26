// ═══════════════════════════════════════════════════════════
//  FolderGuard Pro — Compressor.cpp
//  ZIP file creation with CRC-32 and STORE method
//  (No external zlib needed — pure C++ implementation)
// ═══════════════════════════════════════════════════════════

#include "Compressor.h"
#include <filesystem>
#include <sstream>
#include <iomanip>

namespace fs = std::filesystem;

// ── CRC-32 Table (IEEE polynomial 0xEDB88320) ────────────────
const uint32_t CRC32::TABLE[256] = [] {
    uint32_t table[256];
    for (uint32_t i = 0; i < 256; i++) {
        uint32_t c = i;
        for (int j = 0; j < 8; j++) {
            c = (c & 1) ? (0xEDB88320 ^ (c >> 1)) : (c >> 1);
        }
        table[i] = c;
    }
    // Can't return array directly, so copy into static const below
    // (This lambda trick initialises the const array at startup)
    static uint32_t t[256];
    for (int i = 0; i < 256; i++) t[i] = table[i];
    return *reinterpret_cast<const uint32_t(*)[256]>(t);
}();

uint32_t CRC32::compute(const uint8_t* data, size_t length) {
    uint32_t crc = 0xFFFFFFFF;
    for (size_t i = 0; i < length; i++) {
        crc = TABLE[(crc ^ data[i]) & 0xFF] ^ (crc >> 8);
    }
    return crc ^ 0xFFFFFFFF;
}

// ── DOS time/date from system time ───────────────────────────
static void getDosTime(uint16_t& time, uint16_t& date) {
    std::time_t now = std::time(nullptr);
    std::tm* tm = std::localtime(&now);
    time = ((tm->tm_hour << 11) | (tm->tm_min << 5) | (tm->tm_sec / 2));
    date = (((tm->tm_year - 80) << 9) | ((tm->tm_mon + 1) << 5) | tm->tm_mday);
}

// ── Compress a file into a ZIP ────────────────────────────────
Compressor::Result Compressor::compressFile(
    const std::string& inputPath,
    const std::string& outputPath)
{
    Result result;

    // Read entire input file
    std::ifstream in(inputPath, std::ios::binary | std::ios::ate);
    if (!in.is_open()) {
        result.error = "Cannot open input file: " + inputPath;
        return result;
    }

    size_t fileSize = static_cast<size_t>(in.tellg());
    in.seekg(0);

    std::vector<uint8_t> fileData(fileSize);
    in.read(reinterpret_cast<char*>(fileData.data()), fileSize);
    in.close();

    result.originalSize = fileSize;

    // Compute CRC-32
    uint32_t crc = CRC32::compute(fileData.data(), fileSize);

    // Get just the filename for the ZIP entry name
    std::string entryName = fs::path(inputPath).filename().string();

    // DOS time
    uint16_t dosTime, dosDate;
    getDosTime(dosTime, dosDate);

    // Open output ZIP
    std::ofstream out(outputPath, std::ios::binary);
    if (!out.is_open()) {
        result.error = "Cannot create output file: " + outputPath;
        return result;
    }

    // ── Write Local File Header ──────────────────────────────
    ZipLocalHeader local;
    local.modTime    = dosTime;
    local.modDate    = dosDate;
    local.crc32      = crc;
    local.compSize   = static_cast<uint32_t>(fileSize); // STORE = same size
    local.uncompSize = static_cast<uint32_t>(fileSize);
    local.nameLen    = static_cast<uint16_t>(entryName.size());

    uint32_t localHeaderOffset = 0;

    out.write(reinterpret_cast<const char*>(&local), sizeof(local));
    out.write(entryName.c_str(), entryName.size());

    // ── Write File Data (STORE method — no compression) ───────
    // For a production version, use zlib deflate here
    out.write(reinterpret_cast<const char*>(fileData.data()), fileSize);

    uint32_t centralDirOffset = static_cast<uint32_t>(out.tellp());

    // ── Write Central Directory ───────────────────────────────
    ZipCentralDir central;
    central.modTime      = dosTime;
    central.modDate      = dosDate;
    central.crc32        = crc;
    central.compSize     = static_cast<uint32_t>(fileSize);
    central.uncompSize   = static_cast<uint32_t>(fileSize);
    central.nameLen      = static_cast<uint16_t>(entryName.size());
    central.localOffset  = localHeaderOffset;

    out.write(reinterpret_cast<const char*>(&central), sizeof(central));
    out.write(entryName.c_str(), entryName.size());

    uint32_t centralDirSize =
        static_cast<uint32_t>(out.tellp()) - centralDirOffset;

    // ── Write End of Central Directory Record ────────────────
    ZipEndRecord endRec;
    endRec.centralSize   = centralDirSize;
    endRec.centralOffset = centralDirOffset;

    out.write(reinterpret_cast<const char*>(&endRec), sizeof(endRec));
    out.close();

    result.success        = true;
    result.outputPath     = outputPath;
    result.compressedSize = fs::file_size(outputPath);
    result.ratio          = compressionRatio(fileSize, result.compressedSize);

    return result;
}

// ── Format bytes human-readable ──────────────────────────────
std::string Compressor::formatBytes(uint64_t bytes) {
    std::ostringstream oss;
    if (bytes < 1024)
        oss << bytes << " B";
    else if (bytes < 1024 * 1024)
        oss << std::fixed << std::setprecision(1) << bytes / 1024.0 << " KB";
    else if (bytes < 1024LL * 1024 * 1024)
        oss << std::fixed << std::setprecision(1) << bytes / (1024.0 * 1024) << " MB";
    else
        oss << std::fixed << std::setprecision(2) << bytes / (1024.0 * 1024 * 1024) << " GB";
    return oss.str();
}
