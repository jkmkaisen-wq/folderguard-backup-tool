# FolderGuard Pro

<p align="center">
  <img src="https://img.shields.io/badge/Platform-Windows-blue?style=for-the-badge" />
  <img src="https://img.shields.io/badge/Language-Java%20%7C%20C%2B%2B-orange?style=for-the-badge" />
  <img src="https://img.shields.io/badge/Status-Development-success?style=for-the-badge" />
  <img src="https://img.shields.io/badge/License-MIT-green?style=for-the-badge" />
</p>

<p align="center">
  <strong>A High-Performance Real-Time Folder Backup & Protection System for Windows</strong>
</p>

---

## 📖 Overview

FolderGuard Pro is a high-performance Windows backup solution that continuously monitors folders and automatically creates versioned backups whenever files are created, modified, renamed, or deleted.

The application combines the speed of **Native C++** with the flexibility of **Java**, using **JNI (Java Native Interface)** for communication between the two layers.

Designed for reliability and performance, FolderGuard Pro minimizes CPU usage while ensuring your important files are always protected.

---

# ✨ Features

- ⚡ Real-time folder monitoring
- 📁 Automatic file backup
- 🗂 Backup versioning
- 🗜 Optional ZIP compression
- 🔐 SHA-256 file hashing
- 🚀 Multi-threaded backup engine
- 🔔 Windows toast notifications
- 🔄 Auto-start with Windows
- 📊 Backup statistics
- 🧹 Automatic cleanup of old backups
- 💾 Efficient storage management
- 🖥 Native Windows integration
- 🎨 Java Swing desktop interface

---

# 🏗 Architecture

```text
                    +---------------------------+
                    |       Java GUI            |
                    |   Swing Application       |
                    +------------+--------------+
                                 |
                           JNI Bridge
                                 |
                    +------------v--------------+
                    |      Native C++ DLL       |
                    +------------+--------------+
                                 |
       ------------------------------------------------------------
       |              |               |              |             |
       |              |               |              |             |
  FileWatcher    FileHasher     BackupEngine    Compressor    WinUtils
       |              |               |              |             |
       ------------------------------------------------------------
                                 |
                         Windows Native APIs
```

---

# 🔄 Backup Workflow

```text
             User edits a file
                     │
                     ▼
             FileWatcher detects
                filesystem event
                     │
                     ▼
            FileHasher checks hash
                     │
          ┌──────────┴──────────┐
          │                     │
     No Changes           File Changed
          │                     │
          ▼                     ▼
      Ignore File         Backup Engine
                                │
                                ▼
                      Optional ZIP Compression
                                │
                                ▼
                        Versioned Backup Created
                                │
                                ▼
                      Windows Notification Sent
```

---

# ⚙ Technology Stack

## Java

- Java 17+
- Swing
- JSON Configuration
- JNI Integration

## Native C++

- C++17
- Windows API
- ReadDirectoryChangesW
- Named Pipes
- Windows Registry
- Multithreading
- STL

## Compression

- zlib
- ZIP Archive Format

## Security

- SHA-256
- CRC-32

---

# 📂 Project Structure

```text
FolderGuard-Pro/
│
├── java/
│   ├── GUI
│   ├── Config
│   ├── Backup Manager
│   └── JNI Bridge
│
├── native/
│   ├── BackupEngine.cpp/.h
│   ├── FileWatcher.cpp/.h
│   ├── FileHasher.cpp/.h
│   ├── Compressor.cpp/.h
│   ├── WinUtils.cpp/.h
│   └── JNI Interface
│
├── docs/
│
├── resources/
│
└── README.md
```

---

# 📦 Core Components

## 📁 FileWatcher

Continuously watches folders using the Windows **ReadDirectoryChangesW** API.

### Detects

- File Creation
- File Modification
- File Deletion
- File Rename
- Subdirectory Changes

---

## 🔐 FileHasher

Calculates SHA-256 hashes for every monitored file.

Instead of backing up files simply because their timestamps changed, FolderGuard Pro compares hashes to determine whether the file contents actually changed.

### Benefits

- Eliminates duplicate backups
- Saves storage
- Faster backup decisions
- Higher reliability

---

## 🚀 BackupEngine

The heart of FolderGuard Pro.

Responsibilities include:

- Backup queue management
- Worker thread pool
- Versioned backups
- File copying
- Compression support
- Statistics collection
- Failure handling

---

## 🗜 Compressor

Handles ZIP archive creation.

Features include:

- ZIP Compression
- ZIP Extraction
- CRC-32 Validation
- Compression Ratio Calculation

---

## 🪟 WinUtils

Utility library for Windows-specific operations.

Includes:

- Registry Startup
- Windows Notifications
- Directory Management
- File Utilities
- Timestamp Helpers
- String Conversion

---

# 🔒 Why SHA-256?

Traditional backup software often relies on timestamps.

FolderGuard Pro uses SHA-256 hashing instead.

```text
File Saved
     │
     ▼
Timestamp Changed
     │
     ▼
SHA-256 Hash Compared
     │
 ┌───┴───────────┐
 │               │
Same          Different
 │               │
 ▼               ▼
Skip Backup   Create Backup
```

This prevents unnecessary duplicate backups and significantly reduces storage usage.

---

# 🚀 Performance

FolderGuard Pro is designed with performance as a priority.

✔ Native Windows APIs

✔ Instant filesystem notifications

✔ Multi-threaded backup engine

✔ Low CPU usage

✔ Low memory footprint

✔ Efficient SHA-256 hashing

✔ Optional ZIP compression

✔ Automatic cleanup of old versions

---

# 🛠 Build Requirements

## Java

- Java JDK 17+
- Maven or Gradle

## C++

- Visual Studio 2022
- Windows SDK
- MSVC Compiler
- CMake (Optional)

---

# 🚧 Roadmap

Planned future features:

- Cloud Backup Support
- AES-256 Encryption
- Incremental Backups
- Restore Wizard
- Scheduled Backups
- Backup Analytics Dashboard
- Dark Mode
- Cross-platform Support
- Email Notifications
- Backup Verification

---

# 🤝 Contributing

Contributions are always welcome.

### Clone the repository

```bash
git clone https://github.com/yourusername/FolderGuard-Pro.git
```

### Create a feature branch

```bash
git checkout -b feature/my-feature
```

### Commit your changes

```bash
git commit -m "Add awesome feature"
```

### Push the branch

```bash
git push origin feature/my-feature
```

Finally, open a Pull Request.

---

# 📜 License

This project is licensed under the **MIT License**.

Feel free to use, modify, and distribute this project under the terms of the license.

---

# 👨‍💻 Author

**Abhijit Mathews**

GitHub: **https://github.com/jkmkaisen-wq**

---

# 🙏 Acknowledgements

Special thanks to:

- Microsoft Windows API
- zlib
- Java JNI
- C++ Standard Library

---

# ⭐ Support the Project

If you like this project, please consider giving it a ⭐ on GitHub.

It helps others discover the project and motivates further development.

---

<p align="center">
Made with ❤️ using Java, C++, and Windows Native APIs
</p>
