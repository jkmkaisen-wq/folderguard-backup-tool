package com.folderguard.service;

import com.folderguard.config.BackupConfig;
import org.apache.commons.compress.archivers.zip.*;
import java.io.*;
import java.nio.file.*;
import java.nio.file.attribute.BasicFileAttributes;
import java.text.SimpleDateFormat;
import java.util.*;
import java.util.concurrent.atomic.*;
import java.util.logging.Logger;

public class BackupService {

    private static final Logger log = Logger.getLogger("FolderGuard");
    private final BackupConfig config;

    private final AtomicInteger filesBackedUp = new AtomicInteger(0);
    private final AtomicLong    totalBytes    = new AtomicLong(0);
    private final AtomicInteger filesFailed   = new AtomicInteger(0);
    private volatile String     lastBackup    = "Never";

    public BackupService(BackupConfig config) {
        this.config = config;
        ensureDestinationExists();
    }

    // ?? Full backup of a watched folder ???????????????????????

    public void fullBackup(String watchFolder) {
        log.info("=== Full backup started: [" + watchFolder + "]");

        Path watchPath = Paths.get(watchFolder);

        if (!Files.exists(watchPath)) {
            log.severe("ABORT: Watch folder does not exist: [" + watchFolder + "]");
            return;
        }
        if (!Files.isDirectory(watchPath)) {
            log.severe("ABORT: Watch path is not a directory: [" + watchFolder + "]");
            return;
        }

        ensureDestinationExists();

        // Log exactly where files will go
        String watchFolderName = buildWatchFolderName(watchPath);
        Path destRoot = Paths.get(config.backupDestination).resolve(watchFolderName);
        log.info("Files will be saved to: [" + destRoot + "]");

        int[] counts = {0, 0};

        try {
            Files.walkFileTree(watchPath, new SimpleFileVisitor<>() {
                @Override
                public FileVisitResult visitFile(Path file, BasicFileAttributes attrs) {
                    log.info("  Processing: " + file.getFileName());
                    boolean ok = backupFile(file, watchFolder);
                    if (ok) counts[0]++; else counts[1]++;
                    return FileVisitResult.CONTINUE;
                }

                @Override
                public FileVisitResult visitFileFailed(Path file, IOException exc) {
                    log.warning("  Cannot access: " + file + " - " + exc.getMessage());
                    counts[1]++;
                    return FileVisitResult.CONTINUE;
                }
            });

            log.info("=== Backup complete: backed_up=" + counts[0]
                + " failed=" + counts[1]
                + " dest=[" + destRoot + "]");

        } catch (IOException e) {
            log.severe("Full backup walk failed: " + e.getMessage());
        }
    }

    // ?? Back up a single file ?????????????????????????????????

    public boolean backupFile(Path source, String watchRoot) {
        try {
            if (!Files.exists(source)) {
                log.warning("Source gone: " + source);
                return false;
            }
            if (Files.isDirectory(source)) return false;

            String name = source.getFileName().toString();

            // Skip excluded extensions
            String nameLower = name.toLowerCase();
            for (String excl : config.excludeExtensions) {
                if (nameLower.endsWith(excl.toLowerCase()) || name.startsWith("~$")) {
                    log.fine("Skipping excluded: " + name);
                    return false;
                }
            }

            // Safety: never skip .sql, .bak, .mdf, .ldf
            // (common SQL Server files that should always be backed up)

            if (watchRoot == null || watchRoot.isBlank()) {
                watchRoot = source.getParent().toString();
                log.warning("watchRoot was null, using: " + watchRoot);
            }

            Path watchPath = Paths.get(watchRoot);

            // Build relative path (preserve folder structure)
            Path relParent = null;
            try {
                Path rel = watchPath.relativize(source);
                relParent = rel.getParent();
            } catch (IllegalArgumentException e) {
                log.warning("Cannot relativize - using flat: " + source);
            }

            String timestamp = new SimpleDateFormat("yyyyMMdd_HHmmss").format(new Date());
            String base  = baseName(name);
            String ext   = extension(name);
            String vName = base + "_" + timestamp + ext;

            String watchFolderName = buildWatchFolderName(watchPath);

            Path destDir = Paths.get(config.backupDestination)
                .resolve(watchFolderName)
                .resolve(relParent != null ? relParent : Paths.get(""));

            // *** CREATE DIRECTORY ? most important line ***
            try {
                Files.createDirectories(destDir);
            } catch (IOException mkdirEx) {
                log.severe("Cannot create dest dir [" + destDir + "]: " + mkdirEx.getMessage());
                return false;
            }

            log.info("    Dest dir: [" + destDir + "]");

            Path dest;
            boolean zipped = false;

            if (config.compressBackups && !alreadyCompressed(ext)) {
                Path zipDest = destDir.resolve(vName + ".zip");
                try {
                    zipFile(source, zipDest, name);
                    // Verify zip was actually written
                    if (!Files.exists(zipDest) || Files.size(zipDest) == 0) {
                        throw new IOException("ZIP file empty after write");
                    }
                    dest   = zipDest;
                    zipped = true;
                } catch (IOException zipEx) {
                    log.warning("ZIP failed (" + zipEx.getMessage() + ") - plain copy");
                    Files.deleteIfExists(destDir.resolve(vName + ".zip"));
                    dest = destDir.resolve(vName);
                    Files.copy(source, dest, StandardCopyOption.REPLACE_EXISTING);
                }
            } else {
                dest = destDir.resolve(vName);
                Files.copy(source, dest, StandardCopyOption.REPLACE_EXISTING);
            }

            if (!Files.exists(dest)) {
                log.severe("DEST FILE MISSING AFTER WRITE: " + dest);
                return false;
            }

            long size = Files.size(dest);
            filesBackedUp.incrementAndGet();
            totalBytes.addAndGet(size);
            lastBackup = new SimpleDateFormat("HH:mm:ss dd MMM yyyy").format(new Date());

            log.info("    OK: " + name + (zipped ? " [ZIP]" : "")
                + " -> " + dest + " (" + formatBytes(size) + ")");

            cleanOldVersions(destDir, base, ext);
            return true;

        } catch (Exception e) {
            filesFailed.incrementAndGet();
            log.severe("BACKUP FAILED [" + source + "]: "
                + e.getClass().getSimpleName() + " - " + e.getMessage());
            // Print full stack trace to log
            StringWriter sw = new StringWriter();
            e.printStackTrace(new PrintWriter(sw));
            log.severe(sw.toString());
            return false;
        }
    }

    // ?? ZIP a single file (write to .tmp first, then rename) ??

    private void zipFile(Path src, Path dest, String entryName) throws IOException {
        Path tmp = dest.resolveSibling(dest.getFileName() + ".tmp");
        try {
            try (OutputStream fos = Files.newOutputStream(tmp);
                 ZipArchiveOutputStream zos = new ZipArchiveOutputStream(fos)) {
                ZipArchiveEntry entry = new ZipArchiveEntry(entryName);
                entry.setSize(Files.size(src));
                zos.putArchiveEntry(entry);
                long copied = Files.copy(src, zos);
                if (copied == 0 && Files.size(src) > 0) {
                    throw new IOException("Zero bytes copied into ZIP");
                }
                zos.closeArchiveEntry();
                zos.finish();
            }
            Files.move(tmp, dest, StandardCopyOption.REPLACE_EXISTING);
        } catch (IOException e) {
            Files.deleteIfExists(tmp);
            throw e;
        }
    }

    // ?? Keep only last N versions of each file ????????????????

    private void cleanOldVersions(Path dir, String base, String ext) {
        try {
            if (base.isEmpty()) return;
            String zipSuffix = ext + ".zip";
            File[] all = dir.toFile().listFiles((d, n) ->
                n.startsWith(base + "_") &&
                (n.endsWith(ext) || n.endsWith(zipSuffix))
            );
            if (all == null || all.length <= config.maxBackupVersions) return;
            Arrays.sort(all, Comparator.comparing(File::getName));
            int toDelete = all.length - config.maxBackupVersions;
            for (int i = 0; i < toDelete; i++) {
                boolean del = all[i].delete();
                log.info("Retention: " + (del ? "deleted" : "failed") + " " + all[i].getName());
            }
        } catch (Exception e) {
            log.warning("Retention error: " + e.getMessage());
        }
    }

    // ?? Ensure backup destination folder exists ???????????????

    public void ensureDestinationExists() {
        try {
            Path dest = Paths.get(config.backupDestination);
            Files.createDirectories(dest);
            if (!Files.exists(dest)) {
                log.severe("CRITICAL: Cannot create backup destination: "
                    + config.backupDestination);
            } else {
                log.info("Backup destination ready: " + config.backupDestination);
            }
        } catch (IOException e) {
            log.severe("Cannot create backup destination ["
                + config.backupDestination + "]: " + e.getMessage());
        }
    }

    // ?? Build a safe folder name from the watch path ??????????

    private String buildWatchFolderName(Path watchPath) {
        if (watchPath.getFileName() != null) {
            return watchPath.getFileName().toString();
        }
        // Root drive like C:\ becomes C_
        return watchPath.toString()
            .replace(":\\", "_")
            .replace(":", "_")
            .replace("\\", "_")
            .replace("/", "_");
    }

    // ?? Helpers ???????????????????????????????????????????????

    private String baseName(String f) {
        int d = f.lastIndexOf('.');
        return (d > 0) ? f.substring(0, d) : f;
    }

    private String extension(String f) {
        int d = f.lastIndexOf('.');
        return (d > 0) ? f.substring(d) : "";
    }

    private boolean alreadyCompressed(String ext) {
        if (ext.isEmpty()) return false;
        for (String c : new String[]{
            ".zip", ".gz", ".rar", ".7z", ".bz2",
            ".jpg", ".jpeg", ".png", ".gif", ".webp",
            ".mp4", ".mp3", ".avi", ".mkv", ".mov"})
            if (ext.equalsIgnoreCase(c)) return true;
        return false;
    }

    public String formatBytes(long b) {
        if (b < 1024)               return b + " B";
        if (b < 1024 * 1024)        return String.format("%.1f KB", b / 1024.0);
        if (b < 1024 * 1024 * 1024) return String.format("%.1f MB", b / (1024.0 * 1024));
        return String.format("%.2f GB", b / (1024.0 * 1024 * 1024));
    }

    public int    getFilesBackedUp() { return filesBackedUp.get(); }
    public long   getTotalBytes()    { return totalBytes.get(); }
    public int    getFilesFailed()   { return filesFailed.get(); }
    public String getLastBackup()    { return lastBackup; }
}
