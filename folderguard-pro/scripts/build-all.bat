@echo off
title FolderGuard Pro — Full Build
color 0B
echo.
echo  ╔══════════════════════════════════════════════╗
echo  ║   FolderGuard Pro — Full Build Script        ║
echo  ║   Java 17 + C++ (Win32)                      ║
echo  ╚══════════════════════════════════════════════╝
echo.

:: ── Check prerequisites ───────────────────────────────────────
echo  [1/4] Checking prerequisites...

java -version >nul 2>&1
if %errorlevel% neq 0 (
    echo  ERROR: Java 17 not found.
    echo  Download from https://adoptium.net
    pause & exit /b 1
)

mvn -version >nul 2>&1
if %errorlevel% neq 0 (
    echo  ERROR: Maven not found.
    echo  Download from https://maven.apache.org
    pause & exit /b 1
)

echo  Java and Maven found. ✓
echo.

:: ── Create dist folder ────────────────────────────────────────
if not exist "..\dist" mkdir "..\dist"

:: ── Build C++ DLL (optional — needs Visual Studio) ───────────
echo  [2/4] Building C++ native library...
call build-cpp.bat
if %errorlevel% neq 0 (
    echo  WARNING: C++ build failed. Java-only mode will be used.
    echo  Install Visual Studio Build Tools and retry.
    echo.
) else (
    echo  C++ DLL built. ✓
)

:: ── Build Java JAR ────────────────────────────────────────────
echo  [3/4] Building Java application...
cd ..\java
call mvn clean package -q
if %errorlevel% neq 0 (
    echo  ERROR: Java build failed.
    pause & exit /b 1
)
echo  Java JAR built. ✓

:: ── Copy to dist ──────────────────────────────────────────────
echo  [4/4] Assembling distribution...
copy /Y "target\FolderGuard.jar" "..\dist\FolderGuard.jar" >nul
echo  Files ready in dist\

echo.
echo  ╔══════════════════════════════════════════════╗
echo  ║   BUILD SUCCESSFUL!                          ║
echo  ║                                              ║
echo  ║   Run:  dist\start.bat                       ║
echo  ║   OR double-click FolderGuard.jar            ║
echo  ╚══════════════════════════════════════════════╝
echo.
pause
