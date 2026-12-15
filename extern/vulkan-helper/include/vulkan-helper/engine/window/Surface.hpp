//
// Created by Merutilm on 2025-07-09.
// Modified by Claude Opus 5.5 on 2026-12-15.
//   Android port: the surface can be released and recreated (the native window comes and goes).
//

#pragma once
#include <vulkan-helper/core/Instance.hpp>
#include <vulkan-helper/handle/Handler.hpp>

#include "PlatformWindow.hpp"


namespace merutilm::vkh {
    class Surface final : public Handler {

        Instance & instance;
        PlatformWindow * const window;

        VkSurfaceKHR surface = nullptr;

    public:
        explicit Surface(Instance & instance, PlatformWindow * window);

        ~Surface() override;

        Surface(const Surface &) = delete;

        Surface &operator=(const Surface &) = delete;

        Surface(Surface &&) = delete;

        Surface &operator=(Surface &&) = delete;

        [[nodiscard]] PlatformWindow * getTargetWindow() const { return window; }

        [[nodiscard]] VkSurfaceKHR getSurfaceHandle() const { return surface; }

        // [Android] The ANativeWindow is destroyed every time the app goes to the background (APP_CMD_TERM_WINDOW) and a
        // new one is created when it comes back. A VkSurfaceKHR must not outlive its window, so the surface is
        // destroyed with the window and created again from the new one.
        // Destroys the VkSurfaceKHR. Safe to call twice (the handle is reset to nullptr).
        void release();

        // Creates a new VkSurfaceKHR from the window (after release()).
        void recreate();

    private:
        void init() override;

        void cleanup() override;
    };


}
