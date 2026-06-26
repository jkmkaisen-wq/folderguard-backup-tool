@echo off
title FolderGuard — Build C++ Native Library
color 0B
echo.
echo  ================================================
echo   FolderGuard Pro — Building C++ Native DLL
echo  ================================================
echo.

:: ── Check for Visual Studio compiler ──────────────────────────
where cl.exe >nul 2>&1
if %errorlevel% neq 0 (
    echo  ERROR: cl.exe not found!
    echo.
    echo  You need Visual Studio Build Tools.
    echo  Download from:
    echo  https://visualstudio.microsoft.com/downloads/
    echo  Select: "Desktop development with C++"
    echo.
    echo  OR run this script from "Developer Command Prompt for VS"
    echo  Start Menu > Visual Studio > Developer Command Prompt
    pause
    exit /b 1
)

:: ── Find Java home for JNI headers ────────────────────────────
if "%JAVA_HOME%"=="" (
    echo  ERROR: JAVA_HOME not set!
    echo  Install Java 17 from https://adoptium.net
    echo  Make sure to check "Set JAVA_HOME" during install
    pause
    exit /b 1
)

echo  Java Home: %JAVA_HOME%
echo  Compiler:  cl.exe found
echo.

:: ── Set paths ─────────────────────────────────────────────────
set CPP_SRC=..\cpp\src
set CPP_INC=..\cpp\include
set JNI_INC=%JAVA_HOME%\include
set JNI_WIN=%JAVA_HOME%\include\win32
set OUT_DIR=..\dist

:: Create output dir
if not exist "%OUT_DIR%" mkdir "%OUT_DIR%"

echo  Compiling C++ sources...
echo.

:: ── Compile all C++ source files into one DLL ─────────────────
cl.exe /nologo /EHsc /O2 /LD /MD ^
    /I"%CPP_INC%" ^
    /I"%JNI_INC%" ^
    /I"%JNI_WIN%" ^
    "%CPP_SRC%\FileWatcher.cpp" ^
    "%CPP_SRC%\BackupEngine.cpp" ^
    "%CPP_SRC%\WinUtils.cpp" ^
    "%CPP_SRC%\NativeWatcher.cpp" ^
    /Fe:"%OUT_DIR%\FolderGuardNative.dll" ^
    /link kernel32.lib user32.lib advapi32.lib shell32.lib ^
           ole32.lib oleaut32.lib shlwapi.lib

if %errorlevel% neq 0 (
    echo.
    echo  ✗ C++ build FAILED. See errors above.
    pause
    exit /b 1
)

echo.
echo  ✓ FolderGuardNative.dll built successfully!
echo  Output: %OUT_DIR%\FolderGuardNative.dll
echo.
