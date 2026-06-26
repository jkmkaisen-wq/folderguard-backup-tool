package com.folderguard.jni;

// ===============================================================
//  NativeWatcher.java  -  FolderGuard Pro
//  JNI bridge: Java calls C++ for file watching & backup
// ===============================================================

import java.util.function.Consumer;
import java.util.concurrent.*;
import java.util.Map;
import java.util.concurrent.ConcurrentHashMap;
import java.util.logging.Logger;

public class NativeWatcher {

    private static final Logger log = Logger.getLogger("FolderGuard");

    // -- Load the C++ DLL --------------------------------------
    static {
        try {
            System.loadLibrary("FolderGuardNative");
            log.info("v Native library FolderGuardNative.dll loaded");
        } catch (UnsatisfiedLinkError e) {
            log.severe("x FolderGuardNative.dll not found: " + e.getMessage());
        }
    }

    // -- Native method declarations (in C++ NativeWatcher.cpp) -
    private native boolean nativeInit();
    private native boolean nativeAddWatch(String path);
    private native boolean nativeRemoveWatch(String path);
    private native boolean nativeStart();
    private native void    nativeStop();
    private native void    nativeSubmitBackup(String src, String dest,
                                               String watchRoot,
                                               boolean compress,
                                               int maxVersions);
    private native long    nativeTotalBytes();
    private native int     nativeTotalFiles();
    private native boolean nativeAddToStartup(String exePath);
    private native void    nativeShowNotification(String title, String msg);
    private native void    nativeDestroy();

    // -- Java state --------------------------------------------
    private Consumer<FileChangeEvent> changeHandler;
    private String  backupDestination;
    private String  watchRoot;
    private boolean compressEnabled = true;
    private int     maxVersions     = 10;

    private final Map<String, ScheduledFuture<?>> debounceMap =
        new ConcurrentHashMap<>();
    private final ScheduledExecutorService debouncer =
        Executors.newScheduledThreadPool(2);

    public NativeWatcher(String backupDestination,
                          String watchRoot,
                          Consumer<FileChangeEvent> handler) {
        this.backupDestination = backupDestination;
        this.watchRoot         = watchRoot;
        this.changeHandler     = handler;
        nativeInit();
    }

    // -- Called FROM C++ when a file changes -------------------
    // Signature must match JNI exactly
    public void onFileChange(String filePath, String fileName,
                              String changeType, long fileSize) {
        if (fileName.startsWith("~$") ||
            fileName.endsWith(".tmp") ||
            fileName.endsWith(".temp")) return;

        FileChangeEvent event = new FileChangeEvent(
            filePath, fileName, changeType, fileSize);

        // Debounce 1.5 seconds
        ScheduledFuture<?> ex = debounceMap.get(filePath);
        if (ex != null) ex.cancel(false);

        debounceMap.put(filePath, debouncer.schedule(() -> {
            processChange(event);
            debounceMap.remove(filePath);
        }, 1500, TimeUnit.MILLISECONDS));
    }

    private void processChange(FileChangeEvent event) {
        log.info("[" + event.changeType() + "] " + event.fileName());

        if ("DELETED".equals(event.changeType())) {
            log.info("Deleted file - backup preserved: " + event.fileName());
            return;
        }

        nativeSubmitBackup(event.filePath(), backupDestination,
            watchRoot, compressEnabled, maxVersions);

        if (changeHandler != null) changeHandler.accept(event);
    }

    // -- Public API --------------------------------------------
    public boolean addWatch(String path)    { return nativeAddWatch(path); }
    public boolean removeWatch(String path) { return nativeRemoveWatch(path); }
    public boolean start()                  { return nativeStart(); }

    public void stop() {
        debouncer.shutdownNow();
        nativeStop();
    }

    public void destroy() {
        debouncer.shutdownNow();
        nativeDestroy();
    }

    public void addToStartup(String exePath) { nativeAddToStartup(exePath); }

    public void showNotification(String title, String msg) {
        nativeShowNotification(title, msg);
    }

    public long getTotalBytes() { return nativeTotalBytes(); }
    public int  getTotalFiles() { return nativeTotalFiles(); }

    public void setBackupDestination(String d) { backupDestination = d; }
    public void setWatchRoot(String r)          { watchRoot = r; }
    public void setCompressEnabled(boolean b)   { compressEnabled = b; }
    public void setMaxVersions(int n)           { maxVersions = n; }

    // -- Event record ------------------------------------------
    public record FileChangeEvent(
        String filePath,
        String fileName,
        String changeType,
        long   fileSize) {}
}
