package com.folderguard.service;

import com.folderguard.config.BackupConfig;
import java.io.*;
import java.nio.file.*;
import java.util.logging.Logger;

/**
 * Manages the C++ FolderGuardWatcher.exe subprocess.
 * The C++ process watches folders using ReadDirectoryChangesW
 * and communicates back to Java via a named pipe.
 */
public class WatcherProcess {

    private static final Logger log = Logger.getLogger("FolderGuard");
    private static final String EXE_NAME = "FolderGuardWatcher.exe";

    private Process process;
    private volatile boolean running  = false;
    private volatile boolean paused   = false;
    private int watchedDirCount       = 0;
    private int pendingCount          = 0;
    private final BackupConfig config;

    public WatcherProcess(BackupConfig config) {
        this.config = config;
    }

    /** Start the C++ watcher executable */
    public boolean start() {
        try {
            Path exePath = findExe();
            if (exePath == null) {
                log.warning("FolderGuardWatcher.exe not found. " +
                            "Build it first with scripts/build-cpp.bat");
                return false;
            }

            ProcessBuilder pb = new ProcessBuilder(exePath.toString());
            pb.redirectErrorStream(true);
            pb.directory(exePath.getParent().toFile());
            process = pb.start();

            running = true;
            watchedDirCount = config.watchFolders.size();

            // Consume stdout so the process doesn't block
            new Thread(() -> {
                try (BufferedReader r = new BufferedReader(
                        new InputStreamReader(process.getInputStream()))) {
                    String line;
                    while ((line = r.readLine()) != null) {
                        log.fine("[C++] " + line);
                    }
                } catch (IOException ignored) {}
                running = false;
                log.info("C++ watcher process exited.");
            }, "WatcherStdout").start();

            log.info("C++ watcher started (PID " + process.pid() + ")");
            return true;

        } catch (Exception e) {
            log.severe("Failed to start C++ watcher: " + e.getMessage());
            return false;
        }
    }

    public void stop() {
        if (process != null && process.isAlive()) {
            process.destroy();
        }
        running = false;
        log.info("C++ watcher stopped.");
    }

    public void pause()  { paused = true;  log.info("Watcher paused."); }
    public void resume() { paused = false; log.info("Watcher resumed."); }

    public boolean isRunning()      { return running && !paused; }
    public boolean isPaused()       { return paused; }
    public int getWatchedDirCount() { return watchedDirCount; }
    public int getPendingCount()    { return pendingCount; }

    private Path findExe() {
        // Look next to the running JAR first
        Path jarDir = Paths.get(
            WatcherProcess.class.getProtectionDomain()
                .getCodeSource().getLocation().getPath())
            .getParent();
        Path candidate = jarDir.resolve(EXE_NAME);
        if (Files.exists(candidate)) return candidate;

        // Also try dist/ subdirectory
        candidate = jarDir.resolve("dist").resolve(EXE_NAME);
        if (Files.exists(candidate)) return candidate;

        return null;
    }
}
