package com.folderguard.tray;

// ===============================================================
//  TrayApp.java - FolderGuard Pro
//  Complete Windows System Tray implementation:
//    * Animated shield icon (pulses cyan when backing up)
//    * Right-click popup menu with full controls
//    * Live settings window (dark theme)
//    * Real-time stats (files, bytes, last backup)
//    * Desktop balloon notifications
//    * Folder add/remove with file chooser
//    * Windows startup toggle
// ===============================================================

import com.folderguard.config.BackupConfig;
import com.folderguard.service.BackupService;
import com.folderguard.service.StartupService;
import com.folderguard.service.WatcherProcess;
import com.folderguard.service.PipeClient;

import java.util.ArrayList;
import java.util.logging.Logger;
import java.nio.file.Files;
import java.nio.file.Path;

import javax.swing.*;
import javax.swing.border.*;
import java.awt.*;
import java.awt.event.*;
import java.awt.geom.*;
import java.awt.image.BufferedImage;
import java.io.File;
import java.nio.file.*;
import java.text.SimpleDateFormat;
import java.util.Date;
import java.util.List;
import java.util.concurrent.*;
import java.util.logging.Logger;

public class TrayApp {

    private static final Logger log = Logger.getLogger("FolderGuard");


    // -- Dark theme palette ------------------------------------
    static final Color BG        = new Color(13,  15,  18);
    static final Color SURFACE   = new Color(21,  24,  32);
    static final Color SURFACE2  = new Color(28,  32,  48);
    static final Color BORDER_C  = new Color(36,  40,  64);
    static final Color CYAN      = new Color(0,   229, 200);
    static final Color CYAN_DIM  = new Color(0,   160, 140);
    static final Color GREEN     = new Color(46,  204, 113);
    static final Color RED       = new Color(231, 76,  108);
    static final Color AMBER     = new Color(243, 156, 18);
    static final Color PURPLE    = new Color(168, 85,  247);
    static final Color TEXT      = new Color(212, 216, 232);
    static final Color DIM       = new Color(96,  104, 128);
    static final Color MUTED     = new Color(58,  63,  85);

    // -- State -------------------------------------------------
    private final BackupConfig   config;
    private final BackupService  backupService;
    private final WatcherProcess watcherProcess;
    private final PipeClient     pipeClient;

    private TrayIcon    trayIcon;
    private SystemTray  systemTray;
    private JFrame      settingsFrame;

    // Icon animation
    private final ScheduledExecutorService animator =
        Executors.newSingleThreadScheduledExecutor(r -> {
            Thread t = new Thread(r, "TrayIconAnimator");
            t.setDaemon(true);
            return t;
        });
    private volatile boolean  isBackingUp   = false;
    private volatile float    pulsePhase    = 0f;
    private volatile boolean  iconDirty     = true;

    // Live stats labels (updated by background thread)
    private JLabel liveFiles;
    private JLabel liveBytes;
    private JLabel liveLast;
    private JLabel liveStatus;
    private JLabel liveFolderCount;

    // -- Constructor -------------------------------------------
    public TrayApp(BackupConfig config,
                   BackupService backupService,
                   WatcherProcess watcherProcess,
                   PipeClient pipeClient) {
        this.config         = config;
        this.backupService  = backupService;
        this.watcherProcess = watcherProcess;
        this.pipeClient     = pipeClient;
    }

    // =========================================================
    //  INIT - add icon to system tray
    // =========================================================
    public void init() {
        if (!SystemTray.isSupported()) {
            log.severe("System tray not supported on this platform.");
            return;
        }

        SwingUtilities.invokeLater(() -> {
            try {
                UIManager.setLookAndFeel(UIManager.getSystemLookAndFeelClassName());
            } catch (Exception ignored) {}

            systemTray = SystemTray.getSystemTray();

            // Build the tray icon
            trayIcon = new TrayIcon(
                renderIcon(false, 0f),
                "FolderGuard Pro - Click to open settings",
                buildPopupMenu()
            );
            trayIcon.setImageAutoSize(true);

            // Double-click ? open settings
            trayIcon.addActionListener(e -> openSettings());

            // Add to tray
            try {
                systemTray.add(trayIcon);
                log.info("Tray icon added.");
            } catch (AWTException e) {
                log.severe("Cannot add tray icon: " + e.getMessage());
                return;
            }

            // Start icon animation loop (30 fps)
            animator.scheduleAtFixedRate(this::animateIcon,
                0, 33, TimeUnit.MILLISECONDS);

            // Start stats refresh (every 2 seconds)
            animator.scheduleAtFixedRate(this::refreshLiveStats,
                1, 2, TimeUnit.SECONDS);

            // Welcome notification
            notify("FolderGuard Pro Started",
                "Watching " + config.watchFolders.size() + " folder(s). " +
                "Right-click the shield to manage.");
        });
    }

    // =========================================================
    //  ICON RENDERING - animated shield
    // =========================================================

    /** Called ~30x/second to animate the tray icon */
    private void animateIcon() {
        pulsePhase += 0.08f;
        if (pulsePhase > (float)(Math.PI * 2)) pulsePhase -= (float)(Math.PI * 2);
        if (trayIcon != null) {
            trayIcon.setImage(renderIcon(isBackingUp, pulsePhase));
        }
    }

    /**
     * Renders the shield icon.
     *  idle    ? solid cyan shield with white checkmark
     *  backing ? pulsing glow, animated ring
     */
    private Image renderIcon(boolean active, float phase) {
        int SIZE = 16;
        BufferedImage img = new BufferedImage(SIZE, SIZE,
            BufferedImage.TYPE_INT_ARGB);
        Graphics2D g = img.createGraphics();

        g.setRenderingHint(RenderingHints.KEY_ANTIALIASING,
            RenderingHints.VALUE_ANTIALIAS_ON);
        g.setRenderingHint(RenderingHints.KEY_RENDERING,
            RenderingHints.VALUE_RENDER_QUALITY);

        if (active) {
            // -- Pulsing glow ring --------------------------
            float pulse = (float)(0.5 + 0.5 * Math.sin(phase));
            int alpha = (int)(80 + 120 * pulse);
            g.setColor(new Color(0, 229, 200, alpha));
            g.setStroke(new BasicStroke(1.5f));
            g.drawOval(0, 0, SIZE - 1, SIZE - 1);

            // Spinning arc
            float arcStart = (float) Math.toDegrees(phase * 2);
            g.setColor(CYAN);
            g.setStroke(new BasicStroke(1.8f, BasicStroke.CAP_ROUND,
                BasicStroke.JOIN_ROUND));
            g.drawArc(1, 1, SIZE - 3, SIZE - 3,
                (int) arcStart, 120);
        }

        // -- Shield body ------------------------------------
        // Shield polygon: top-center ? right ? bottom-right-curve ? bottom-point ? left
        GeneralPath shield = new GeneralPath();
        shield.moveTo(8, 1);          // top center
        shield.lineTo(14, 3.5f);      // top right
        shield.lineTo(14, 9);         // right side
        shield.curveTo(14, 12, 11, 13.5f, 8, 15);  // bottom right curve
        shield.curveTo(5, 13.5f, 2, 12, 2, 9);     // bottom left curve
        shield.lineTo(2, 3.5f);       // left side
        shield.closePath();

        // Fill
        if (active) {
            float pulse2 = (float)(0.7 + 0.3 * Math.sin(phase));
            g.setColor(new Color(
                (int)(0   * pulse2),
                (int)(229 * pulse2),
                (int)(200 * pulse2)
            ));
        } else {
            g.setColor(CYAN);
        }
        g.fill(shield);

        // Subtle inner highlight
        GeneralPath highlight = new GeneralPath();
        highlight.moveTo(8, 2.5f);
        highlight.lineTo(12.5f, 4.5f);
        highlight.lineTo(12.5f, 8.5f);
        highlight.curveTo(12.5f, 10, 10.5f, 11.5f, 8, 12.5f);
        highlight.closePath();
        g.setColor(new Color(255, 255, 255, 30));
        g.fill(highlight);

        // Border
        g.setColor(new Color(0, 180, 160));
        g.setStroke(new BasicStroke(0.8f));
        g.draw(shield);

        // -- Checkmark or spinner ---------------------------
        g.setStroke(new BasicStroke(1.5f, BasicStroke.CAP_ROUND,
            BasicStroke.JOIN_ROUND));

        if (active) {
            // Spinning dots (progress indicator)
            g.setColor(Color.WHITE);
            for (int i = 0; i < 4; i++) {
                float angle = phase * 2 + (float)(i * Math.PI / 2);
                float cx = 8 + 2.5f * (float) Math.cos(angle);
                float cy = 8 + 2.5f * (float) Math.sin(angle);
                float alpha2 = (float)(0.3 + 0.7 * ((i + 1) / 4.0));
                g.setColor(new Color(1f, 1f, 1f, alpha2));
                g.fillOval((int)(cx - 0.8f), (int)(cy - 0.8f), 2, 2);
            }
        } else {
            // Static checkmark
            g.setColor(Color.WHITE);
            g.drawLine(5, 8, 7, 10);
            g.drawLine(7, 10, 11, 6);
        }

        g.dispose();

        // Scale up 2? for high-DPI (Windows scales it anyway, but looks sharper)
        BufferedImage big = new BufferedImage(32, 32,
            BufferedImage.TYPE_INT_ARGB);
        Graphics2D g2 = big.createGraphics();
        g2.setRenderingHint(RenderingHints.KEY_INTERPOLATION,
            RenderingHints.VALUE_INTERPOLATION_BICUBIC);
        g2.drawImage(img, 0, 0, 32, 32, null);
        g2.dispose();
        return big;
    }

    // =========================================================
    //  POPUP MENU - right-click on tray icon
    // =========================================================
    private PopupMenu buildPopupMenu() {
        PopupMenu menu = new PopupMenu();
        menu.setFont(new Font("Segoe UI", Font.PLAIN, 12));

        // -- Header (not clickable) -------------------------
        MenuItem header = new MenuItem("?  FolderGuard Pro");
        header.setEnabled(false);
        menu.add(header);
        menu.addSeparator();

        // -- Status line ------------------------------------
        MenuItem statusItem = new MenuItem(getStatusLine());
        statusItem.setEnabled(false);
        menu.add(statusItem);
        menu.addSeparator();

        // -- Settings ---------------------------------------
        MenuItem openSettings = new MenuItem("?   Settings & Folders...");
        openSettings.addActionListener(e -> openSettings());
        menu.add(openSettings);

        // -- Open backup folder -----------------------------
        MenuItem openDest = new MenuItem("?  Open Backup Folder");
        openDest.addActionListener(e -> {
            try {
                File dest = new File(config.backupDestination);
                if (!dest.exists()) dest.mkdirs();
                Desktop.getDesktop().open(dest);
            } catch (Exception ex) {
                notify("Error", "Cannot open backup folder: " + ex.getMessage());
            }
        });
        menu.add(openDest);

        // -- View log ---------------------------------------
        MenuItem viewLog = new MenuItem("?  View Activity Log");
        viewLog.addActionListener(e -> {
            try {
                File log2 = BackupConfig.LOG_FILE.toFile();
                if (log2.exists()) Desktop.getDesktop().open(log2);
                else notify("Log", "No activity logged yet.");
            } catch (Exception ex) {
                notify("Error", "Cannot open log file.");
            }
        });
        menu.add(viewLog);

        menu.addSeparator();

        // -- Backup now -------------------------------------
        MenuItem backupNow = new MenuItem("?  Backup All Folders Now");
        backupNow.addActionListener(e -> triggerFullBackup());
        menu.add(backupNow);

        // -- Pause / Resume ---------------------------------
        MenuItem pauseItem = new MenuItem("?  Pause Auto-Backup");
        pauseItem.addActionListener(e -> {
            if (watcherProcess.isRunning()) {
                watcherProcess.pause();
                pauseItem.setLabel("?  Resume Auto-Backup");
                notify("Paused", "Auto-backup paused. Click Resume to continue.");
                trayIcon.setToolTip("FolderGuard Pro - PAUSED");
            } else {
                watcherProcess.resume();
                pauseItem.setLabel("?  Pause Auto-Backup");
                notify("Resumed", "Auto-backup is active again.");
                trayIcon.setToolTip("FolderGuard Pro - Active");
            }
        });
        menu.add(pauseItem);

        menu.addSeparator();

        // -- About ------------------------------------------
        MenuItem about = new MenuItem("?  About FolderGuard Pro");
        about.addActionListener(e -> showAbout());
        menu.add(about);

        // -- Exit -------------------------------------------
        MenuItem exitItem = new MenuItem("?  Exit FolderGuard");
        exitItem.addActionListener(e -> confirmExit());
        menu.add(exitItem);

        return menu;
    }

    private String getStatusLine() {
        boolean running = watcherProcess.isRunning();
        int folders = config.watchFolders.size();
        return running
            ? "* Active  |  " + folders + " folder(s) watched"
            : "o Watcher stopped";
    }

    // =========================================================
    //  SETTINGS WINDOW - full dark-themed settings UI
    // =========================================================
    public void openSettings() {
        if (settingsFrame != null && settingsFrame.isVisible()) {
            settingsFrame.toFront();
            settingsFrame.requestFocus();
            return;
        }

        settingsFrame = new JFrame("FolderGuard Pro - Settings");
        settingsFrame.setSize(680, 640);
        settingsFrame.setLocationRelativeTo(null);
        settingsFrame.setDefaultCloseOperation(JFrame.DISPOSE_ON_CLOSE);
        settingsFrame.setResizable(false);

        // Custom title bar colour (Windows 11 can't change this, but content
        // background starts right below it)
        settingsFrame.setIconImage(renderIcon(false, 0f));

        JPanel root = new JPanel(new BorderLayout());
        root.setBackground(BG);

        root.add(buildSettingsHeader(),  BorderLayout.NORTH);
        root.add(buildSettingsMain(),    BorderLayout.CENTER);
        root.add(buildSettingsFooter(),  BorderLayout.SOUTH);

        settingsFrame.setContentPane(root);
        settingsFrame.setVisible(true);

        // Refresh live labels immediately
        refreshLiveStats();
    }

    // -- Header strip -----------------------------------------
    private JPanel buildSettingsHeader() {
        JPanel p = panel(SURFACE, new BorderLayout());
        p.setBorder(new EmptyBorder(14, 20, 14, 20));

        // Left: app name + version
        JPanel left = panel(SURFACE, new BorderLayout(0, 2));
        left.add(label("?  FolderGuard Pro", 17, Font.BOLD, Color.WHITE),
            BorderLayout.NORTH);
        left.add(label("v1.0.0  .  Java " +
            System.getProperty("java.version") + "  +  C++ Native Engine",
            10, Font.PLAIN, DIM), BorderLayout.SOUTH);
        p.add(left, BorderLayout.WEST);

        // Right: live status badge
        liveStatus = label(
            watcherProcess.isRunning() ? "* ACTIVE" : "* STOPPED",
            11, Font.BOLD,
            watcherProcess.isRunning() ? GREEN : RED);
        p.add(liveStatus, BorderLayout.EAST);

        // Cyan underline
        JPanel underline = new JPanel();
        underline.setBackground(CYAN);
        underline.setPreferredSize(new Dimension(0, 2));
        p.add(underline, BorderLayout.SOUTH);

        return p;
    }

    // -- Main content ------------------------------------------
    private JPanel buildSettingsMain() {
        JPanel main = new JPanel();
        main.setLayout(new BoxLayout(main, BoxLayout.Y_AXIS));
        main.setBackground(BG);
        main.setBorder(new EmptyBorder(16, 20, 16, 20));

        // -- Stats bar --------------------------------------
        JPanel stats = panel(SURFACE, new GridLayout(1, 4, 8, 0));
        stats.setBorder(BorderFactory.createCompoundBorder(
            new LineBorder(BORDER_C, 1, true),
            new EmptyBorder(10, 12, 10, 12)));
        stats.setMaximumSize(new Dimension(Integer.MAX_VALUE, 62));
        stats.setAlignmentX(Component.LEFT_ALIGNMENT);

        liveFiles       = label("-", 16, Font.BOLD, CYAN);
        liveBytes       = label("-", 16, Font.BOLD, CYAN);
        liveLast        = label("-", 10, Font.PLAIN, TEXT);
        liveFolderCount = label("-", 16, Font.BOLD, CYAN);

        stats.add(statBox("Files Backed Up",  liveFiles));
        stats.add(statBox("Data Saved",       liveBytes));
        stats.add(statBox("Last Backup",      liveLast));
        stats.add(statBox("Folders Watched",  liveFolderCount));

        main.add(stats);
        main.add(strut(16));

        // -- Watched Folders --------------------------------
        main.add(sectionRow("Watched Folders", CYAN));
        main.add(strut(6));

        DefaultListModel<String> listModel = new DefaultListModel<>();
        config.watchFolders.forEach(listModel::addElement);

        JList<String> folderList = buildFolderList(listModel);
        JScrollPane scrollPane = buildScrollPane(folderList, 115);
        main.add(scrollPane);
        main.add(strut(8));

        // Folder action buttons
        JPanel fbtns = panel(BG, new FlowLayout(FlowLayout.LEFT, 8, 0));
        fbtns.setAlignmentX(Component.LEFT_ALIGNMENT);

        JButton addBtn = btn("+ Add Folder", CYAN);
        addBtn.addActionListener(e -> addFolder(listModel));

        JButton removeBtn = btn("? Remove Selected", RED);
        removeBtn.addActionListener(e -> removeFolder(folderList, listModel));

        JButton openBtn = btn("? Open Selected", DIM);
        openBtn.addActionListener(e -> {
            String sel = folderList.getSelectedValue();
            if (sel != null) {
                try { Desktop.getDesktop().open(new File(sel)); }
                catch (Exception ex) { notify("Error", "Cannot open folder"); }
            }
        });

        fbtns.add(addBtn);
        fbtns.add(removeBtn);
        fbtns.add(openBtn);
        main.add(fbtns);
        main.add(strut(16));

        // -- Backup Destination -----------------------------
        main.add(sectionRow("Backup Destination", CYAN));
        main.add(strut(6));

        JTextField destField = buildTextField(config.backupDestination);
        JButton browseBtn = btn("Browse...", DIM);
        browseBtn.addActionListener(e -> {
            JFileChooser fc = new JFileChooser(config.backupDestination);
            fc.setFileSelectionMode(JFileChooser.DIRECTORIES_ONLY);
            fc.setDialogTitle("Select backup destination");
            if (fc.showOpenDialog(settingsFrame) == JFileChooser.APPROVE_OPTION) {
                String p = fc.getSelectedFile().getAbsolutePath();
                destField.setText(p);
                config.backupDestination = p;
                config.save();
            }
        });

        JPanel destRow = panel(BG, new BorderLayout(8, 0));
        destRow.setAlignmentX(Component.LEFT_ALIGNMENT);
        destRow.setMaximumSize(new Dimension(Integer.MAX_VALUE, 34));
        destRow.add(destField, BorderLayout.CENTER);
        destRow.add(browseBtn, BorderLayout.EAST);
        main.add(destRow);
        main.add(strut(16));

        // -- Options ----------------------------------------
        main.add(sectionRow("Options", CYAN));
        main.add(strut(6));

        JCheckBox cbCompress = checkbox(
            "?  Compress backups with ZIP (saves disk space)",
            config.compressBackups);
        cbCompress.addActionListener(e -> {
            config.compressBackups = cbCompress.isSelected();
            config.save();
        });

        JCheckBox cbStartup = checkbox(
            "?  Start automatically with Windows",
            config.startWithWindows);
        cbStartup.addActionListener(e -> {
            config.startWithWindows = cbStartup.isSelected();
            config.save();
            if (cbStartup.isSelected())
                StartupService.addToStartup(StartupService.getJarPath());
            else
                StartupService.removeFromStartup();
        });

        JCheckBox cbNotif = checkbox(
            "?  Show desktop notifications when files are backed up",
            config.showNotifications);
        cbNotif.addActionListener(e -> {
            config.showNotifications = cbNotif.isSelected();
            config.save();
        });

        JPanel versRow = panel(BG, new FlowLayout(FlowLayout.LEFT, 6, 0));
        versRow.setAlignmentX(Component.LEFT_ALIGNMENT);
        versRow.add(label("?  Keep last", 12, Font.PLAIN, TEXT));
        SpinnerNumberModel spinModel = new SpinnerNumberModel(
            config.maxBackupVersions, 1, 100, 1);
        JSpinner versSpinner = new JSpinner(spinModel);
        versSpinner.setPreferredSize(new Dimension(60, 26));
        styleSpinner(versSpinner);
        versSpinner.addChangeListener(e -> {
            config.maxBackupVersions = (int) versSpinner.getValue();
            config.save();
        });
        versRow.add(versSpinner);
        versRow.add(label("versions per file", 12, Font.PLAIN, TEXT));

        main.add(cbCompress); main.add(strut(4));
        main.add(cbStartup);  main.add(strut(4));
        main.add(cbNotif);    main.add(strut(6));
        main.add(versRow);    main.add(strut(14));

        // -- C++ Engine status ------------------------------
        JPanel engineBox = panel(SURFACE2, new BorderLayout());
        engineBox.setBorder(BorderFactory.createCompoundBorder(
            new LineBorder(watcherProcess.isRunning() ? CYAN_DIM : BORDER_C, 1, true),
            new EmptyBorder(10, 14, 10, 14)));
        engineBox.setMaximumSize(new Dimension(Integer.MAX_VALUE, 48));
        engineBox.setAlignmentX(Component.LEFT_ALIGNMENT);

        String engineTxt = watcherProcess.isRunning()
            ? "v  C++ Engine (ReadDirectoryChangesW)  |  " +
              watcherProcess.getWatchedDirCount() + " directories  |  " +
              "Pending tasks: " + watcherProcess.getPendingCount()
            : "x  C++ Watcher not running - build FolderGuardWatcher.exe first";

        Color engineColor = watcherProcess.isRunning() ? GREEN : AMBER;
        JLabel engLbl = label(engineTxt, 11, Font.PLAIN, engineColor);
        engineBox.add(engLbl, BorderLayout.CENTER);

        // Refresh button
        JButton refreshBtn = btn("? Refresh", DIM);
        refreshBtn.addActionListener(e -> refreshLiveStats());
        engineBox.add(refreshBtn, BorderLayout.EAST);
        main.add(engineBox);

        return main;
    }

    // -- Footer ------------------------------------------------
    private JPanel buildSettingsFooter() {
        JPanel footer = panel(SURFACE, new FlowLayout(FlowLayout.RIGHT, 10, 10));
        footer.setBorder(new MatteBorder(1, 0, 0, 0, BORDER_C));

        // Open Log button - helps user see what actually happened
        JButton openLog = btn("? View Log", DIM);
        openLog.addActionListener(e -> {
            try {
                File logFile = BackupConfig.LOG_FILE.toFile();
                if (logFile.exists()) Desktop.getDesktop().open(logFile);
                else notify("Log", "No activity logged yet.");
            } catch (Exception ex) {
                notify("Error", "Cannot open log: " + ex.getMessage());
            }
        });

        // Test button - backs up a single test file so user can verify
        JButton testBtn = btn("? Test Backup", AMBER);
        testBtn.addActionListener(e -> runTestBackup());

        JButton backupAll = btn("? Backup All Now", GREEN);
        backupAll.addActionListener(e -> triggerFullBackup());

        JButton saveClose = btn("v Save & Close", CYAN);
        saveClose.addActionListener(e -> {
            config.save();
            if (settingsFrame != null) settingsFrame.dispose();
            notify("Saved", "Settings saved. FolderGuard is running.");
        });

        footer.add(openLog);
        footer.add(testBtn);
        footer.add(backupAll);
        footer.add(saveClose);
        return footer;
    }

    /** Creates a tiny test file, backs it up, then verifies it arrived */
    private void runTestBackup() {
        new Thread(() -> {
            try {
                // Create a temp test file
                Path testFile = Files.createTempFile("FolderGuard_TEST_", ".txt");
                Files.writeString(testFile,
                    "FolderGuard test backup - " + new java.util.Date());

                backupService.ensureDestinationExists();

                // Use the backup destination itself as both source and watchRoot
                // so the test doesn't need a watched folder configured
                String testRoot = testFile.getParent().toString();
                boolean ok = backupService.backupFile(testFile, testRoot);

                Files.deleteIfExists(testFile); // clean up source

                if (ok) {
                    // Find and open the backup folder
                    SwingUtilities.invokeLater(() -> {
                        int choice = JOptionPane.showConfirmDialog(settingsFrame,
                            "v Test backup succeeded!\n\n" +
                            "Backup destination:\n" +
                            config.backupDestination + "\n\n" +
                            "Open backup folder now?",
                            "Test Passed", JOptionPane.YES_NO_OPTION,
                            JOptionPane.INFORMATION_MESSAGE);
                        if (choice == JOptionPane.YES_OPTION) {
                            try {
                                Desktop.getDesktop().open(
                                    new File(config.backupDestination));
                            } catch (Exception ex) {
                                notify("Error", "Cannot open folder: " + ex.getMessage());
                            }
                        }
                    });
                } else {
                    SwingUtilities.invokeLater(() ->
                        JOptionPane.showMessageDialog(settingsFrame,
                            "x Test backup FAILED.\n\n" +
                            "Check the log for details:\n" +
                            BackupConfig.LOG_FILE + "\n\n" +
                            "Common causes:\n" +
                            "* Backup destination folder is read-only\n" +
                            "* Disk is full\n" +
                            "* Destination path contains special characters",
                            "Test Failed", JOptionPane.ERROR_MESSAGE)
                    );
                }
            } catch (Exception ex) {
                log.severe("Test backup exception: " + ex.getMessage());
                SwingUtilities.invokeLater(() ->
                    JOptionPane.showMessageDialog(settingsFrame,
                        "Test backup error:\n" + ex.getMessage(),
                        "Error", JOptionPane.ERROR_MESSAGE)
                );
            }
        }, "FolderGuard-TestBackup").start();
    }

    // =========================================================
    //  ACTIONS
    // =========================================================

    /** Add folder dialog + start watching */
    private void addFolder(DefaultListModel<String> model) {
        JFileChooser fc = new JFileChooser();
        fc.setFileSelectionMode(JFileChooser.DIRECTORIES_ONLY);
        fc.setDialogTitle("Select folder to watch");
        if (fc.showOpenDialog(settingsFrame) != JFileChooser.APPROVE_OPTION) return;

        String path = fc.getSelectedFile().getAbsolutePath();
        if (model.contains(path)) {
            notify("Already Watched", path + " is already in the list.");
            return;
        }

        // Verify path exists before adding
        if (!new File(path).exists()) {
            JOptionPane.showMessageDialog(settingsFrame,
                "Folder not found:\n" + path,
                "Invalid Folder", JOptionPane.ERROR_MESSAGE);
            return;
        }

        model.addElement(path);
        config.watchFolders.add(path);
        config.save();
        if (liveFolderCount != null)
            liveFolderCount.setText(String.valueOf(config.watchFolders.size()));

        pipeClient.addWatch(path);

        String folderName = fc.getSelectedFile().getName();
        int filesBefore   = backupService.getFilesBackedUp();

        notify("Folder Added", "Starting initial backup of \"" + folderName + "\"...");
        setBackingUp(true);

        new Thread(() -> {
            // Ensure destination folder exists BEFORE backup starts
            backupService.ensureDestinationExists();
            backupService.fullBackup(path);
            setBackingUp(false);

            int delta  = backupService.getFilesBackedUp() - filesBefore;
            int failed = backupService.getFilesFailed();

            String msg = delta + " file(s) backed up to:\n" +
                         config.backupDestination +
                         (failed > 0 ? "\n(" + failed + " failed - check log)" : "");

            notify("Initial Backup Done v", msg);
            refreshLiveStats();
            log.info("Initial backup done for [" + path + "]: " + delta + " files");
        }, "FolderGuard-InitialBackup").start();
    }

    /** Remove selected folder from watching */
    private void removeFolder(JList<String> list, DefaultListModel<String> model) {
        String sel = list.getSelectedValue();
        if (sel == null) {
            JOptionPane.showMessageDialog(settingsFrame,
                "Please select a folder to remove first.",
                "No Selection", JOptionPane.INFORMATION_MESSAGE);
            return;
        }
        int confirm = JOptionPane.showConfirmDialog(settingsFrame,
            "Stop watching:\n" + sel + "\n\n" +
            "Existing backups will NOT be deleted.",
            "Remove Folder", JOptionPane.YES_NO_OPTION);
        if (confirm == JOptionPane.YES_OPTION) {
            model.removeElement(sel);
            config.watchFolders.remove(sel);
            config.save();
            pipeClient.removeWatch(sel);
            liveFolderCount.setText(String.valueOf(config.watchFolders.size()));
            notify("Folder Removed", "No longer watching: " + sel);
        }
    }

    /** Full backup of all watched folders */
    private void triggerFullBackup() {
        if (config.watchFolders.isEmpty()) {
            notify("No Folders", "Add folders to watch in Settings first.");
            return;
        }

        // Snapshot counts BEFORE so we can compute delta
        int filesBefore  = backupService.getFilesBackedUp();
        long bytesBefore = backupService.getTotalBytes();

        notify("Backup Started",
            "Backing up " + config.watchFolders.size() + " folder(s) to:\n" +
            config.backupDestination);
        setBackingUp(true);

        // Run each folder sequentially in one background thread so
        // "complete" fires only after ALL folders are done
        new Thread(() -> {
            backupService.ensureDestinationExists();

            for (String folder : new ArrayList<>(config.watchFolders)) {
                log.info("Backing up folder: " + folder);
                backupService.fullBackup(folder);
            }

            setBackingUp(false);
            refreshLiveStats();

            int  filesNow  = backupService.getFilesBackedUp();
            long bytesNow  = backupService.getTotalBytes();
            int  delta     = filesNow  - filesBefore;
            long bytesDelta = bytesNow - bytesBefore;
            int  failed    = backupService.getFilesFailed();

            String summary = delta + " file(s) copied  ("
                + backupService.formatBytes(bytesDelta) + ")"
                + (failed > 0 ? "  |  " + failed + " failed - check log" : "");

            notify("Backup Complete v", summary);
            log.info("Backup complete: " + summary);

        }, "FolderGuard-FullBackup").start();
    }

    /** About dialog */
    private void showAbout() {
        String msg = """
            FolderGuard Pro v1.0.0
            
            Automatic local folder backup tool
            Built with Java 17 + C++ (Win32 API)
            
            File watching engine:
              Windows ReadDirectoryChangesW
              via I/O Completion Ports (IOCP)
            
            Backup engine:
              CopyFileExW + ZIP compression
              4-thread worker pool
            
            Java UI:
              Swing + system tray (AWT)
              Dark theme dashboard
            
            Config location:
            %APPDATA%\\FolderGuard\\config.json
            """;
        JOptionPane.showMessageDialog(settingsFrame,
            msg, "About FolderGuard Pro",
            JOptionPane.INFORMATION_MESSAGE,
            new ImageIcon(renderIcon(false, 0f)));
    }

    /** Confirm exit and shut everything down */
    private void confirmExit() {
        int r = JOptionPane.showConfirmDialog(null,
            "Exit FolderGuard Pro?\n\nAuto-backup will stop until you restart.",
            "Confirm Exit", JOptionPane.YES_NO_OPTION,
            JOptionPane.WARNING_MESSAGE);
        if (r == JOptionPane.YES_OPTION) {
            animator.shutdownNow();
            watcherProcess.stop();
            pipeClient.disconnect();
            if (systemTray != null && trayIcon != null)
                systemTray.remove(trayIcon);
            System.exit(0);
        }
    }

    // =========================================================
    //  LIVE STATS REFRESH
    // =========================================================
    private void refreshLiveStats() {
        SwingUtilities.invokeLater(() -> {
            if (liveFiles == null) return;
            liveFiles.setText(String.valueOf(backupService.getFilesBackedUp()));
            liveBytes.setText(backupService.formatBytes(backupService.getTotalBytes()));
            liveLast.setText(backupService.getLastBackup());
            liveFolderCount.setText(String.valueOf(config.watchFolders.size()));

            if (liveStatus != null) {
                boolean running = watcherProcess.isRunning();
                liveStatus.setText(running ? "* ACTIVE" : "* STOPPED");
                liveStatus.setForeground(running ? GREEN : RED);
            }

            // Update tooltip with live data
            if (trayIcon != null) {
                trayIcon.setToolTip(
                    "FolderGuard Pro  |  " +
                    backupService.getFilesBackedUp() + " files backed up  |  " +
                    config.watchFolders.size() + " folder(s) watched"
                );
            }
        });
    }

    // =========================================================
    //  PUBLIC API
    // =========================================================

    /** Show a Windows balloon notification */
    public void notify(String title, String message) {
        if (!config.showNotifications || trayIcon == null) return;
        trayIcon.displayMessage(title, message, TrayIcon.MessageType.INFO);
        log.info("[NOTIFY] " + title + ": " + message);
    }

    /** Switch the icon animation on/off */
    public void setBackingUp(boolean active) {
        this.isBackingUp = active;
    }

    // =========================================================
    //  UI COMPONENT HELPERS
    // =========================================================

    private JPanel statBox(String labelText, JLabel valueLabel) {
        JPanel p = panel(SURFACE, new BorderLayout(0, 2));
        JLabel lbl = label(labelText, 9, Font.PLAIN, DIM);
        lbl.setHorizontalAlignment(SwingConstants.CENTER);
        valueLabel.setHorizontalAlignment(SwingConstants.CENTER);
        valueLabel.setFont(new Font("Consolas", Font.BOLD, 15));
        p.add(valueLabel, BorderLayout.CENTER);
        p.add(lbl, BorderLayout.SOUTH);
        return p;
    }

    private JPanel sectionRow(String title, Color accentColor) {
        JPanel row = new JPanel(new BorderLayout());
        row.setBackground(BG);
        row.setAlignmentX(Component.LEFT_ALIGNMENT);
        row.setMaximumSize(new Dimension(Integer.MAX_VALUE, 22));

        JLabel lbl = label(title, 11, Font.BOLD, Color.WHITE);
        row.add(lbl, BorderLayout.WEST);

        // Accent line fills the rest
        JPanel line = new JPanel();
        line.setBackground(accentColor);
        line.setPreferredSize(new Dimension(0, 1));
        JPanel lineWrap = new JPanel(new BorderLayout());
        lineWrap.setBackground(BG);
        lineWrap.setBorder(new EmptyBorder(0, 10, 0, 0));
        lineWrap.add(line, BorderLayout.SOUTH);
        row.add(lineWrap, BorderLayout.CENTER);
        return row;
    }

    private JList<String> buildFolderList(DefaultListModel<String> model) {
        JList<String> list = new JList<>(model);
        list.setBackground(SURFACE);
        list.setForeground(TEXT);
        list.setFont(new Font("Consolas", Font.PLAIN, 11));
        list.setSelectionBackground(new Color(0, 180, 160, 60));
        list.setSelectionForeground(Color.WHITE);
        list.setBorder(new EmptyBorder(4, 8, 4, 8));

        // Custom cell renderer: show folder icon + path
        list.setCellRenderer(new DefaultListCellRenderer() {
            @Override
            public Component getListCellRendererComponent(
                JList<?> l, Object value, int idx,
                boolean selected, boolean focused) {
                JLabel lbl = (JLabel) super.getListCellRendererComponent(
                    l, "  ?  " + value, idx, selected, focused);
                lbl.setBackground(selected ? new Color(0, 180, 160, 60) : SURFACE);
                lbl.setForeground(selected ? CYAN : TEXT);
                lbl.setFont(new Font("Consolas", Font.PLAIN, 11));
                lbl.setBorder(new EmptyBorder(3, 4, 3, 4));
                return lbl;
            }
        });
        return list;
    }

    private JScrollPane buildScrollPane(JComponent c, int height) {
        JScrollPane sp = new JScrollPane(c);
        sp.setBackground(SURFACE);
        sp.setBorder(new LineBorder(BORDER_C));
        sp.getViewport().setBackground(SURFACE);
        sp.setMaximumSize(new Dimension(Integer.MAX_VALUE, height));
        sp.setAlignmentX(Component.LEFT_ALIGNMENT);

        // Style scrollbar
        sp.getVerticalScrollBar().setBackground(SURFACE2);
        sp.getVerticalScrollBar().setForeground(BORDER_C);
        return sp;
    }

    private JTextField buildTextField(String text) {
        JTextField f = new JTextField(text);
        f.setBackground(SURFACE);
        f.setForeground(TEXT);
        f.setCaretColor(CYAN);
        f.setFont(new Font("Consolas", Font.PLAIN, 11));
        f.setBorder(BorderFactory.createCompoundBorder(
            new LineBorder(BORDER_C),
            new EmptyBorder(4, 8, 4, 8)));
        return f;
    }

    private void styleSpinner(JSpinner s) {
        s.setBackground(SURFACE);
        s.setForeground(TEXT);
        s.setFont(new Font("Segoe UI", Font.PLAIN, 12));
        JComponent editor = s.getEditor();
        if (editor instanceof JSpinner.DefaultEditor de) {
            de.getTextField().setBackground(SURFACE);
            de.getTextField().setForeground(TEXT);
            de.getTextField().setCaretColor(CYAN);
            de.getTextField().setFont(new Font("Consolas", Font.PLAIN, 12));
            de.getTextField().setBorder(new EmptyBorder(2, 4, 2, 4));
        }
    }

    private JPanel panel(Color bg, LayoutManager lm) {
        JPanel p = new JPanel(lm);
        p.setBackground(bg);
        return p;
    }

    private JLabel label(String text, int size, int style, Color color) {
        JLabel l = new JLabel(text);
        l.setFont(new Font("Segoe UI", style, size));
        l.setForeground(color);
        return l;
    }

    private JButton btn(String text, Color fg) {
        JButton b = new JButton(text);
        b.setForeground(fg);
        b.setBackground(SURFACE);
        b.setFont(new Font("Segoe UI", Font.BOLD, 11));
        b.setBorder(BorderFactory.createCompoundBorder(
            new LineBorder(fg.darker(), 1, true),
            new EmptyBorder(5, 12, 5, 12)));
        b.setFocusPainted(false);
        b.setContentAreaFilled(true);
        b.setCursor(Cursor.getPredefinedCursor(Cursor.HAND_CURSOR));

        // Hover effect
        b.addMouseListener(new MouseAdapter() {
            @Override public void mouseEntered(MouseEvent e) {
                b.setBackground(new Color(fg.getRed(), fg.getGreen(),
                    fg.getBlue(), 30));
            }
            @Override public void mouseExited(MouseEvent e) {
                b.setBackground(SURFACE);
            }
        });
        return b;
    }

    private JCheckBox checkbox(String text, boolean selected) {
        JCheckBox cb = new JCheckBox(text, selected);
        cb.setBackground(BG);
        cb.setForeground(TEXT);
        cb.setFont(new Font("Segoe UI", Font.PLAIN, 12));
        cb.setAlignmentX(Component.LEFT_ALIGNMENT);
        cb.setFocusPainted(false);
        return cb;
    }

    private Component strut(int h) {
        return Box.createVerticalStrut(h);
    }
}
