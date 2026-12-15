//
// Created by Merutilm on 2025-07-09.
// Modified by Claude Opus 5.5 on 2026-12-15.
//   Android port: release()/recreate() for the native window lifecycle.
//

#include <vulkan-helper/engine/window/Surface.hpp>

#include <vulkan/vulkan_core.h>

namespace merutilm::vkh {
    Surface::Surface(Instance & instance, PlatformWindow * window) : instance(instance), window(window) {
        Surface::init();
    }

    Surface::~Surface() {
        Surface::cleanup();
    }

    void Surface::init() {
        surface = window->createSurface(instance.getInstanceHandle());
    }

    void Surface::cleanup() {
        release();
    }

    void Surface::release() {
        if (surface != nullptr) {
            vkDestroySurfaceKHR(instance.getInstanceHandle(), surface, nullptr);
            surface = nullptr;
        }
    }

    void Surface::recreate() {
        release();
        surface = window->createSurface(instance.getInstanceHandle());
    }
}
