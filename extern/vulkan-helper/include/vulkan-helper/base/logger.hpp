//
// Created by Merutilm on 2025-08-13.
// Modified by Claude Opus 5.5 on 2026-12-15.
//   Android port: log output goes to logcat (tag "RFF"); the GTK dialogs are desktop-Linux only.
//

#pragma once
#include <vulkan-helper/base/pch.hpp>
#ifdef __ANDROID__
// [Android] stdout/stderr of an app are not shown anywhere on Android, so every log line is sent to logcat
// (read it with: adb logcat -s RFF). RffActivity also dumps it to prev_run_log.txt on the next start.
#include <android/log.h>
#endif

namespace merutilm::vkh {
    struct logger {
        logger() = delete;

        template<typename... Args>
        static void log_err_silent(std::format_string<Args...> message, Args &&...args) {
            const std::tm tm = get_tm();
#ifdef __ANDROID__
            __android_log_print(ANDROID_LOG_ERROR, "RFF", "%s", std::format(message, std::forward<Args>(args)...).c_str());
            (void) tm;
#else
            std::cerr << current_put_time(&tm) << " | " << std::format(message, std::forward<Args>(args)...) << "\n"
                      << std::flush;
#endif
        }


        template<typename... Args>
        static void log_err(std::format_string<Args...> message, Args &&...args) {
            log_err_silent(message, std::forward<Args>(args)...);
            std::string fmt = std::format(message, std::forward<Args>(args)...);
#ifdef _WIN32
            MessageBox(nullptr, fmt.data(), "Error", MB_ICONERROR | MB_OK);
#endif
            // The Android NDK also defines __linux__, but there is no GTK on Android -> desktop Linux only.
#if defined(__linux__) && !defined(__ANDROID__)
            gtk_init_check(nullptr, nullptr);
            GtkWidget *dialog = gtk_message_dialog_new(nullptr, GTK_DIALOG_MODAL, GTK_MESSAGE_ERROR, GTK_BUTTONS_OK,
                                                       "%s", fmt.data());
            gtk_window_set_title(GTK_WINDOW(dialog), "Error");
            gtk_widget_show_all(dialog);
            gtk_dialog_run(GTK_DIALOG(dialog));
            gtk_widget_destroy(dialog);

            while (gtk_events_pending())
                gtk_main_iteration();
#endif
        }

        template<typename... Args>
        static bool messagebox_yn(const std::string &title, std::format_string<Args...> message, Args &&...args) {
            std::string fmt = std::format(message, std::forward<Args>(args)...);
#ifdef _WIN32
            int result = MessageBox(nullptr, fmt.data(), title.data(), MB_ICONWARNING | MB_OKCANCEL);
            return result == IDOK;
#endif
#if defined(__linux__) && !defined(__ANDROID__)
            gtk_init_check(nullptr, nullptr);
            GtkWidget *dialog = gtk_message_dialog_new(nullptr, GTK_DIALOG_MODAL, GTK_MESSAGE_WARNING,
                                                       GTK_BUTTONS_OK_CANCEL, "%s", fmt.data());
            gtk_window_set_title(GTK_WINDOW(dialog), title.data());
            gtk_widget_show_all(dialog);
            const gint response = gtk_dialog_run(GTK_DIALOG(dialog));
            gtk_widget_destroy(dialog);

            while (gtk_events_pending())
                gtk_main_iteration();
            return response == GTK_RESPONSE_OK;
#endif
#ifdef __ANDROID__
            // [Android] No blocking modal dialog from the render thread: log the question and answer "OK".
            __android_log_print(ANDROID_LOG_WARN, "RFF", "%s: %s", title.c_str(), fmt.c_str());
            return true;
#endif
        }

        template<typename... Args>
        static void log(std::format_string<Args...> message, Args &&...args) {
            const std::tm tm = get_tm();
#ifdef __ANDROID__
            __android_log_print(ANDROID_LOG_INFO, "RFF", "%s", std::format(message, std::forward<Args>(args)...).c_str());
            (void) tm;
#else
            std::cout << current_put_time(&tm) << " | " << std::format(message, std::forward<Args>(args)...) << "\n"
                      << std::flush;
#endif
        }

        static std::tm get_tm() {
            const auto t = std::chrono::system_clock::now();
            const auto time = std::chrono::system_clock::to_time_t(t);
            std::tm tm = {};
#ifdef _WIN32
            localtime_s(&tm, &time);
#elif defined(__linux__) || defined(__ANDROID__)
            localtime_r(&time, &tm);
#endif
            return tm;
        }

        static std::string current_put_time(const std::tm *const tm) {
            std::ostringstream oss;
            oss << std::put_time(tm, "%Y/%m/%d, %H:%M:%S");
            return oss.str();
        }
    };
} // namespace merutilm::vkh
