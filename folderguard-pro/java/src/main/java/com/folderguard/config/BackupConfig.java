package com.folderguard.config;

import com.google.gson.Gson;
import com.google.gson.GsonBuilder;
import java.nio.file.*;
import java.util.*;

public class BackupConfig {

    public static final Path CONFIG_DIR =
        Paths.get(System.getenv("APPDATA"), "FolderGuard");
    public static final Path LOG_FILE   = CONFIG_DIR.resolve("backup.log");
    private static final Path CONFIG_FILE = CONFIG_DIR.resolve("config.json");

    public List<String> watchFolders      = new ArrayList<>();
    public String  backupDestination      = defaultDest();
    public boolean compressBackups        = true;
    public boolean startWithWindows       = true;
    public boolean showNotifications      = true;
    public int     maxBackupVersions      = 10;
    public List<String> excludeExtensions = new ArrayList<>(
        List.of(".tmp", ".temp", ".log", ".lck", "~$"));

    public static BackupConfig load() {
        try {
            Files.createDirectories(CONFIG_DIR);
            if (Files.exists(CONFIG_FILE)) {
                BackupConfig c = new Gson().fromJson(
                    Files.readString(CONFIG_FILE), BackupConfig.class);
                return c != null ? c : new BackupConfig();
            }
        } catch (Exception e) {
            System.err.println("Config load error: " + e.getMessage());
        }
        BackupConfig c = new BackupConfig();
        c.save();
        return c;
    }

    public void save() {
        try {
            Files.createDirectories(CONFIG_DIR);
            Files.writeString(CONFIG_FILE,
                new GsonBuilder().setPrettyPrinting().create().toJson(this));
        } catch (Exception e) {
            System.err.println("Config save error: " + e.getMessage());
        }
    }

    private static String defaultDest() {
        return Paths.get(System.getProperty("user.home"),
            "FolderGuard-Backups").toString();
    }
}
