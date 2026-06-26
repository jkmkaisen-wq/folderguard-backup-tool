package com.folderguard;

import com.folderguard.config.BackupConfig;
import com.folderguard.service.*;
import com.folderguard.tray.TrayApp;

import javax.swing.*;
import java.awt.*;
import java.io.*;
import java.nio.channels.FileLock;
import java.nio.file.*;
import java.util.logging.*;

public class FolderGuardApp {

    private static final Logger log = Logger.getLogger("FolderGuard");

    public static void main(String[] args) throws Exception {

        if (!acquireLock()) {
            JOptionPane.showMessageDialog(null,
                "FolderGuard is already running!\n" +
                "Check the system tray (bottom-right).",
                "Already Running", JOptionPane.INFORMATION_MESSAGE);
            System.exit(0);
        }

        System.setProperty("java.awt.headless", "false");

        if (!SystemTray.isSupported()) {
            JOptionPane.showMessageDialog(null,
                "System tray is not supported on this system.",
                "Error", JOptionPane.ERROR_MESSAGE);
            System.exit(1);
        }

        setupLogging();

        log.info("========================================");
        log.info("  FolderGuard Pro v1.0.0 starting...   ");
        log.info("  Java " + System.getProperty("java.version"));
        log.info("========================================");

        BackupConfig config = BackupConfig.load();
        log.info("Config: " + config.watchFolders.size() + " folder(s) configured");

        BackupService   backup  = new BackupService(config);
        WatcherProcess  watcher = new WatcherProcess(config);
        PipeClient      pipe    = new PipeClient();
        TrayApp         tray    = new TrayApp(config, backup, watcher, pipe);

        // Start C++ watcher subprocess (falls back gracefully if not found)
        if (watcher.start()) {
            Thread.sleep(800);     // give the process time to create its pipe
            pipe.connect();
        }

        // Register all configured folders with C++ watcher
        for (String folder : config.watchFolders) {
            pipe.addWatch(folder);
        }

        // Show tray icon
        tray.init();

        // Windows startup
        if (config.startWithWindows) {
            String jar = StartupService.getJarPath();
            if (!jar.isEmpty()) StartupService.addToStartup(jar);
        }

        // First-run welcome
        if (config.watchFolders.isEmpty()) {
            SwingUtilities.invokeLater(() -> {
                JOptionPane.showMessageDialog(null,
                    "Welcome to FolderGuard Pro!\n\n" +
                    "Right-click the ? shield icon in your system tray\n" +
                    "? Settings & Folders  ?  Add Folder\n\n" +
                    "Every file change will be backed up instantly!",
                    "Welcome! ?", JOptionPane.INFORMATION_MESSAGE);
            });
        }

        Runtime.getRuntime().addShutdownHook(new Thread(() -> {
            log.info("Shutting down FolderGuard...");
            watcher.stop();
            pipe.disconnect();
        }));

        log.info("FolderGuard Pro running - shield icon in system tray.");
    }

    private static void setupLogging() {
        try {
            Files.createDirectories(BackupConfig.CONFIG_DIR);
            FileHandler fh = new FileHandler(
                BackupConfig.LOG_FILE.toString(), true);
            fh.setFormatter(new SimpleFormatter());
            Logger root = Logger.getLogger("FolderGuard");
            root.addHandler(fh);
            root.setLevel(Level.ALL);
        } catch (Exception e) {
            System.err.println("Logging setup failed: " + e.getMessage());
        }
    }

    private static RandomAccessFile lockRaf;
    private static FileLock lock;

    private static boolean acquireLock() {
        try {
            Files.createDirectories(BackupConfig.CONFIG_DIR);
            lockRaf = new RandomAccessFile(
                BackupConfig.CONFIG_DIR.resolve(".lock").toFile(), "rw");
            lock = lockRaf.getChannel().tryLock();
            return lock != null;
        } catch (Exception e) { return false; }
    }
}
