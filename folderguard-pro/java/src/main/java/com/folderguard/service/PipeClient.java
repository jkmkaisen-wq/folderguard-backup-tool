package com.folderguard.service;

import java.io.*;
import java.util.logging.Logger;

/**
 * Sends commands to the C++ watcher via Windows Named Pipe.
 * Pipe name: \\.\pipe\FolderGuardPipe
 *
 * Commands:
 *   ADD_WATCH:<path>
 *   REMOVE_WATCH:<path>
 *   SHUTDOWN
 */
public class PipeClient {

    private static final Logger log = Logger.getLogger("FolderGuard");
    private static final String PIPE_NAME = "\\\\.\\pipe\\FolderGuardPipe";

    private RandomAccessFile pipe;
    private boolean connected = false;

    public boolean connect() {
        for (int attempt = 0; attempt < 5; attempt++) {
            try {
                pipe = new RandomAccessFile(PIPE_NAME, "rw");
                connected = true;
                log.info("Connected to C++ pipe: " + PIPE_NAME);
                return true;
            } catch (Exception e) {
                try { Thread.sleep(500); } catch (InterruptedException ignored) {}
            }
        }
        log.warning("Could not connect to C++ named pipe. " +
                    "Falling back to Java-only mode.");
        return false;
    }

    public void addWatch(String path) {
        send("ADD_WATCH:" + path);
    }

    public void removeWatch(String path) {
        send("REMOVE_WATCH:" + path);
    }

    public void disconnect() {
        send("SHUTDOWN");
        try {
            if (pipe != null) pipe.close();
        } catch (IOException ignored) {}
        connected = false;
    }

    private void send(String command) {
        if (!connected || pipe == null) {
            log.fine("Pipe not connected - command ignored: " + command);
            return;
        }
        try {
            pipe.writeBytes(command + "\n");
            log.fine("Sent to C++: " + command);
        } catch (IOException e) {
            log.warning("Pipe write failed: " + e.getMessage());
            connected = false;
        }
    }

    public boolean isConnected() { return connected; }
}
