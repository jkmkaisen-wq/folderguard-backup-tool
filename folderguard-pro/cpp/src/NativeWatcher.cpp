// ═══════════════════════════════════════════════════════════════
//  NativeWatcher.cpp  —  FolderGuard Pro
//  JNI bridge: connects Java to the C++ FileWatcher & BackupEngine
//  Java calls these functions, C++ does the heavy lifting
// ═══════════════════════════════════════════════════════════════

#include <jni.h>
#include "../include/FileWatcher.h"
#include "../include/BackupEngine.h"
#include "../include/WinUtils.h"
#include <memory>
#include <iostream>

// ── Global instances (one per JVM) ────────────────────────────
static std::unique_ptr<FileWatcher>  g_watcher;
static std::unique_ptr<BackupEngine> g_engine;
static JavaVM*  g_jvm        = nullptr;
static jobject  g_callbackObj = nullptr;
static jmethodID g_onChangeMethod = nullptr;

// ── Helper: call back into Java from C++ ──────────────────────

static void fireJavaCallback(const FileChangeEvent& event) {
    if (!g_jvm || !g_callbackObj || !g_onChangeMethod) return;

    JNIEnv* env = nullptr;
    bool attached = false;

    // Attach this C++ thread to the JVM
    jint res = g_jvm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_8);
    if (res == JNI_EDETACHED) {
        g_jvm->AttachCurrentThread(reinterpret_cast<void**>(&env), nullptr);
        attached = true;
    }

    if (!env) return;

    // Convert wide strings to Java strings
    std::string pathStr  = WinUtils::narrow(event.filePath);
    std::string nameStr  = WinUtils::narrow(event.fileName);
    std::string typeStr  = event.changeTypeStr();

    jstring jPath = env->NewStringUTF(pathStr.c_str());
    jstring jName = env->NewStringUTF(nameStr.c_str());
    jstring jType = env->NewStringUTF(typeStr.c_str());
    jlong   jSize = static_cast<jlong>(event.fileSize);

    // Call Java method: onFileChange(String path, String name, String type, long size)
    env->CallVoidMethod(g_callbackObj, g_onChangeMethod,
                         jPath, jName, jType, jSize);

    env->DeleteLocalRef(jPath);
    env->DeleteLocalRef(jName);
    env->DeleteLocalRef(jType);

    if (attached) g_jvm->DetachCurrentThread();
}

// ═══════════════════════════════════════════════════════════════
//  JNI exported functions — called from Java NativeWatcher.java
// ═══════════════════════════════════════════════════════════════

extern "C" {

// ── Initialize the native watcher ────────────────────────────
JNIEXPORT jboolean JNICALL
Java_com_folderguard_jni_NativeWatcher_nativeInit(
    JNIEnv* env, jobject obj)
{
    env->GetJavaVM(&g_jvm);
    g_callbackObj = env->NewGlobalRef(obj);

    // Find the Java callback method
    jclass cls = env->GetObjectClass(obj);
    g_onChangeMethod = env->GetMethodID(cls,
        "onFileChange",
        "(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;J)V"
    );

    if (!g_onChangeMethod) {
        std::cerr << "[JNI] Could not find onFileChange method!" << std::endl;
        return JNI_FALSE;
    }

    // Create FileWatcher with callback that fires into Java
    g_watcher = std::make_unique<FileWatcher>(fireJavaCallback);

    // Default excluded extensions
    g_watcher->setExcludedExtensions({
        L".tmp", L".temp", L".log", L".lck", L".swp"
    });

    // Create BackupEngine with 4 worker threads
    g_engine = std::make_unique<BackupEngine>(4);
    g_engine->start();

    std::cout << "[JNI] NativeWatcher initialized." << std::endl;
    return JNI_TRUE;
}

// ── Add a folder to watch ─────────────────────────────────────
JNIEXPORT jboolean JNICALL
Java_com_folderguard_jni_NativeWatcher_nativeAddWatch(
    JNIEnv* env, jobject, jstring jPath)
{
    if (!g_watcher) return JNI_FALSE;
    const char* path = env->GetStringUTFChars(jPath, nullptr);
    std::wstring wpath = WinUtils::widen(std::string(path));
    env->ReleaseStringUTFChars(jPath, path);
    return g_watcher->addWatch(wpath, true) ? JNI_TRUE : JNI_FALSE;
}

// ── Remove a folder from watching ────────────────────────────
JNIEXPORT jboolean JNICALL
Java_com_folderguard_jni_NativeWatcher_nativeRemoveWatch(
    JNIEnv* env, jobject, jstring jPath)
{
    if (!g_watcher) return JNI_FALSE;
    const char* path = env->GetStringUTFChars(jPath, nullptr);
    std::wstring wpath = WinUtils::widen(std::string(path));
    env->ReleaseStringUTFChars(jPath, path);
    return g_watcher->removeWatch(wpath) ? JNI_TRUE : JNI_FALSE;
}

// ── Start watching ────────────────────────────────────────────
JNIEXPORT jboolean JNICALL
Java_com_folderguard_jni_NativeWatcher_nativeStart(
    JNIEnv*, jobject)
{
    if (!g_watcher) return JNI_FALSE;
    return g_watcher->start() ? JNI_TRUE : JNI_FALSE;
}

// ── Stop watching ─────────────────────────────────────────────
JNIEXPORT void JNICALL
Java_com_folderguard_jni_NativeWatcher_nativeStop(
    JNIEnv*, jobject)
{
    if (g_watcher) g_watcher->stop();
    if (g_engine)  g_engine->stop();
}

// ── Submit a file for backup ──────────────────────────────────
JNIEXPORT void JNICALL
Java_com_folderguard_jni_NativeWatcher_nativeSubmitBackup(
    JNIEnv* env, jobject,
    jstring jSource, jstring jDest,
    jstring jWatchRoot, jboolean jCompress, jint jMaxVersions)
{
    if (!g_engine) return;

    auto toWide = [&](jstring js) -> std::wstring {
        const char* s = env->GetStringUTFChars(js, nullptr);
        std::wstring w = WinUtils::widen(s);
        env->ReleaseStringUTFChars(js, s);
        return w;
    };

    BackupTask task;
    task.sourcePath    = toWide(jSource);
    task.destRootPath  = toWide(jDest);
    task.watchRootPath = toWide(jWatchRoot);
    task.compress      = jCompress == JNI_TRUE;
    task.maxVersions   = static_cast<int>(jMaxVersions);

    g_engine->submitBackup(task);
}

// ── Get stats ─────────────────────────────────────────────────
JNIEXPORT jlong JNICALL
Java_com_folderguard_jni_NativeWatcher_nativeTotalBytes(
    JNIEnv*, jobject)
{
    return g_engine ? static_cast<jlong>(g_engine->totalBytesCopied()) : 0L;
}

JNIEXPORT jint JNICALL
Java_com_folderguard_jni_NativeWatcher_nativeTotalFiles(
    JNIEnv*, jobject)
{
    return g_engine ? static_cast<jint>(g_engine->totalFilesBackedUp()) : 0;
}

// ── Add to Windows startup ────────────────────────────────────
JNIEXPORT jboolean JNICALL
Java_com_folderguard_jni_NativeWatcher_nativeAddToStartup(
    JNIEnv* env, jobject, jstring jExePath)
{
    const char* p = env->GetStringUTFChars(jExePath, nullptr);
    std::wstring wpath = WinUtils::widen(p);
    env->ReleaseStringUTFChars(jExePath, p);
    return WinUtils::addToStartup(L"FolderGuard", wpath) ?
           JNI_TRUE : JNI_FALSE;
}

// ── Show Windows notification ─────────────────────────────────
JNIEXPORT void JNICALL
Java_com_folderguard_jni_NativeWatcher_nativeShowNotification(
    JNIEnv* env, jobject, jstring jTitle, jstring jMsg)
{
    const char* t = env->GetStringUTFChars(jTitle, nullptr);
    const char* m = env->GetStringUTFChars(jMsg,   nullptr);
    WinUtils::showNotification(WinUtils::widen(t), WinUtils::widen(m));
    env->ReleaseStringUTFChars(jTitle, t);
    env->ReleaseStringUTFChars(jMsg,   m);
}

// ── Cleanup ───────────────────────────────────────────────────
JNIEXPORT void JNICALL
Java_com_folderguard_jni_NativeWatcher_nativeDestroy(
    JNIEnv* env, jobject)
{
    if (g_watcher) { g_watcher->stop(); g_watcher.reset(); }
    if (g_engine)  { g_engine->stop();  g_engine.reset();  }
    if (g_callbackObj) {
        env->DeleteGlobalRef(g_callbackObj);
        g_callbackObj = nullptr;
    }
    g_jvm = nullptr;
    std::cout << "[JNI] NativeWatcher destroyed." << std::endl;
}

} // extern "C"
