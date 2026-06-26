package com.folderguard.service;

import java.io.File;
import java.util.logging.Logger;

public class StartupService {

    private static final Logger log = Logger.getLogger("FolderGuard");
    private static final String APP_NAME = "FolderGuard";

    public static boolean addToStartup(String jarPath) {
        if (jarPath == null || jarPath.isEmpty()) return false;
        try {
            String cmd = "\"" + getJavawPath() + "\" -jar \"" + jarPath + "\"";
            ProcessBuilder pb = new ProcessBuilder(
                "reg", "add",
                "HKCU\\Software\\Microsoft\\Windows\\CurrentVersion\\Run",
                "/v", APP_NAME, "/t", "REG_SZ", "/d", cmd, "/f");
            pb.redirectErrorStream(true);
            int exit = pb.start().waitFor();
            if (exit == 0) log.info("Added to Windows startup.");
            return exit == 0;
        } catch (Exception e) {
            log.warning("Could not add to startup: " + e.getMessage());
            return false;
        }
    }

    public static boolean removeFromStartup() {
        try {
            ProcessBuilder pb = new ProcessBuilder(
                "reg", "delete",
                "HKCU\\Software\\Microsoft\\Windows\\CurrentVersion\\Run",
                "/v", APP_NAME, "/f");
            pb.redirectErrorStream(true);
            int exit = pb.start().waitFor();
            if (exit == 0) log.info("Removed from Windows startup.");
            return exit == 0;
        } catch (Exception e) {
            return false;
        }
    }

    public static boolean isInStartup() {
        try {
            ProcessBuilder pb = new ProcessBuilder(
                "reg", "query",
                "HKCU\\Software\\Microsoft\\Windows\\CurrentVersion\\Run",
                "/v", APP_NAME);
            pb.redirectErrorStream(true);
            return pb.start().waitFor() == 0;
        } catch (Exception e) { return false; }
    }

    public static String getJarPath() {
        try {
            return new File(StartupService.class.getProtectionDomain()
                .getCodeSource().getLocation().toURI()).getAbsolutePath();
        } catch (Exception e) { return ""; }
    }

    private static String getJavawPath() {
        return System.getProperty("java.home") +
               File.separator + "bin" + File.separator + "javaw.exe";
    }
}
