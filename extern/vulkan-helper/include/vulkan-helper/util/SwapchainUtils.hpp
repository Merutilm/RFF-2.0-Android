//
// Created by Merutilm on 2025-07-26.
// Modified by Claude Opus 5.5 on 2026-12-15.
//   Android port: a frame is skipped instead of throwing when no swapchain image can be acquired.
//

#pragma once
#include <vulkan-helper/engine/context/WindowContext.hpp>


namespace merutilm::vkh {
    struct SwapchainUtils {
        SwapchainUtils() = delete;


        template<typename F>
            requires std::is_invocable_r_v<void, F, uint32_t>
        static void tryRenderFrame(WindowContext &wc, uint32_t *frameIndex, F &&renderer);

        static void changeFrameIndex(Core &core, uint32_t *frameIndex);

        // Returns nullopt when no image could be acquired: the swapchain was released (app in background) or the
        // acquire returned VK_ERROR_OUT_OF_DATE_KHR / VK_ERROR_SURFACE_LOST_KHR (rotation, window destroyed).
        // The original threw an exception there, which on Android happened on every trip to the home screen.
        static std::optional<uint32_t> begin(WindowContext &wc, uint32_t frameIndex);

        static void end(WindowContext &wc, uint32_t frameIndex, uint32_t swapchainImageIndex);
    };

    template<typename F>
        requires std::is_invocable_r_v<void, F, unsigned>
    void SwapchainUtils::tryRenderFrame(WindowContext &wc, uint32_t *frameIndex, F &&renderer) {
        changeFrameIndex(wc.core, frameIndex);
        const auto swapchainImageIndex = begin(wc, *frameIndex);
        if (!swapchainImageIndex.has_value()) {
            return; // frame skipped; begin() already posted a resize event so the swapchain gets rebuilt
        }
        renderer(*swapchainImageIndex);
        end(wc, *frameIndex, *swapchainImageIndex);
    }

} // namespace merutilm::vkh
