//
// Created by Merutilm on 2025-06-08.
// Modified by Claude Opus 5.5 on 2026-12-15.
//   Android port: file dialogs through the Storage Access Framework (RffActivity.pickFile) instead of NFD.
//

#include "IOUtilities.h"

#include <filesystem>
#include <format>

#ifdef __ANDROID__
#include <GLFW/glfw3.h>
#include <jni.h>
#include <atomic>
#include <chrono>
#include <thread>
#include <vulkan-helper/util/ExecutableUtils.hpp>
#else
#include <nfd.hpp>
#endif

#include "../util/Utilities.h"


#ifdef __ANDROID__
// [Android] File dialogs = Storage Access Framework (the system file picker), opened by RffActivity.pickFile().
// The picker is another activity and answers asynchronously on the Java UI thread (onActivityResult ->
// nativeFilePicked). The RFF thread that asked waits for it with this small state machine:
//   0 idle --ioFileDialog()--> 1 waiting --nativeFilePicked()--> 2 done --ioFileDialog() returns--> 0 idle
// SAF hands out content:// URIs, not paths, while RFF reads and writes with std::fstream. RffActivity therefore
// works with temp files in the app cache:
//   open : the document is copied to a temp file first, its path is returned.
//   save : the path of an empty temp file is returned. RFF writes it as usual; RffActivity.commitExports() (polled
//          about once per second from glfwPollEvents) copies it to the chosen document once its size and
//          mtime have been stable for 700 ms, then deletes it.
namespace {
    std::atomic<int> g_pickState{0}; // 0 idle, 1 waiting, 2 done
    std::string g_pickResult;
}

// Called by RffActivity on the Java UI thread. path: temp file path, or null when the picker was cancelled.
// g_pickResult is written before the (sequentially consistent) store of g_pickState, so the waiting thread sees it complete.
extern "C" JNIEXPORT void JNICALL Java_com_merutilm_rff_RffActivity_nativeFilePicked(JNIEnv *env, jobject, jstring path) {
    g_pickResult.clear();
    if (path != nullptr) {
        const char *c = env->GetStringUTFChars(path, nullptr);
        g_pickResult = c;
        env->ReleaseStringUTFChars(path, c);
    }
    g_pickState.store(2);
}
#endif

namespace merutilm::rff2 {
#ifdef __ANDROID__
    std::unique_ptr<std::filesystem::path> IOUtilities::ioFileDialog(const std::string_view desc, const char type,
                                                                     const std::string_view extension) {
        (void) desc;
        if (type != OPEN_FILE && type != SAVE_FILE) return nullptr;
        android_app *app = glfwAndroidGetApp();
        if (!app) return nullptr;

        // JNI calls need a JNIEnv of the calling thread; attach this native thread to the JVM if it is not yet.
        JavaVM *vm = app->activity->vm;
        JNIEnv *env = nullptr;
        bool attached = false;
        if (vm->GetEnv(reinterpret_cast<void **>(&env), JNI_VERSION_1_6) == JNI_EDETACHED) {
            if (vm->AttachCurrentThread(&env, nullptr) != JNI_OK) return nullptr;
            attached = true;
        }
        jobject act = app->activity->clazz;
        jclass cls = env->GetObjectClass(act);
        jmethodID m = env->GetMethodID(cls, "pickFile", "(ILjava/lang/String;)V");
        env->DeleteLocalRef(cls);
        if (!m) {
            env->ExceptionClear();
            if (attached) vm->DetachCurrentThread();
            return nullptr;
        }
        g_pickResult.clear();
        g_pickState.store(1);
        jstring ext = env->NewStringUTF(std::string(extension).c_str());
        env->CallVoidMethod(act, m, static_cast<jint>(type), ext);
        env->DeleteLocalRef(ext);
        if (env->ExceptionCheck()) {
            env->ExceptionClear();
            g_pickState.store(0);
            if (attached) vm->DetachCurrentThread();
            return nullptr;
        }
        if (attached) vm->DetachCurrentThread();

        // The picker is a separate activity: our window is destroyed while it is open. Keep pumping the looper
        // (acking APP_CMD_*), but defer swapchain/surface teardown notifications to the main loop.
        while (g_pickState.load() == 1) {
            glfwAndroidPumpDeferred(50);
            if (app->destroyRequested) {
                g_pickState.store(0);
                return nullptr;
            }
        }
        g_pickState.store(0);
        if (g_pickResult.empty()) return nullptr;
        return std::make_unique<std::filesystem::path>(g_pickResult);
    }

    std::unique_ptr<std::filesystem::path> IOUtilities::ioDirectoryDialog() {
        // [Android] No directory picker (SAF trees can not be used as plain paths): keyframes for the video export
        // go to an app-private folder (<filesDir>/keyframes), which is created when missing.
        const auto dir = vkh::ExecutableUtils::getExecutablePath().parent_path().parent_path() / "keyframes";
        std::error_code ec;
        std::filesystem::create_directories(dir, ec);
        return std::make_unique<std::filesystem::path>(dir);
    }
#else
    std::unique_ptr<std::filesystem::path> IOUtilities::ioFileDialog(const std::string_view desc, const char type,
                                                                     const std::string_view extension) {

        NFD::UniquePath outPath;

        const nfdfilteritem_t filterItem[] = {
            { desc.data(), extension.data() }
        };

        nfdresult_t result;

        switch (type)
        {
            case OPEN_FILE:
                result = NFD::OpenDialog(
                    outPath,
                    filterItem,
                    1,
                    nullptr);
                break;

            case SAVE_FILE:
                result = NFD::SaveDialog(
                    outPath,
                    filterItem,
                    1,
                    nullptr,
                    nullptr);
                break;

            default:
                return nullptr;
        }

        if (result != NFD_OKAY)
            return nullptr;

        std::filesystem::path path(outPath.get());

        if (!path.has_extension())
            path.replace_extension(extension);

        return std::make_unique<std::filesystem::path>(std::move(path));
    }

    std::unique_ptr<std::filesystem::path> IOUtilities::ioDirectoryDialog() {
        NFD::UniquePath outPath;

        const nfdresult_t result = NFD::PickFolder(outPath);

        if (result != NFD_OKAY)
            return nullptr;

        return std::make_unique<std::filesystem::path>(outPath.get());
    }
#endif

    std::string IOUtilities::fileNameFormat(const unsigned int n, const std::string_view extension) {
        return std::format("{:04d}.{}", n, extension);
    }


    std::filesystem::path IOUtilities::generateFilename(const std::filesystem::path &dir, const std::string_view extension, uint32_t *cnt = nullptr) {
        unsigned int n = 0;
        std::filesystem::path p = dir;
        do {
            ++n;
            p = dir / fileNameFormat(n, extension);
        } while (std::filesystem::exists(p));
        if (cnt) *cnt = n;
        return p;
    }
}
