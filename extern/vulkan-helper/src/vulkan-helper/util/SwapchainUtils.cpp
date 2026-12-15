//
// Created by Merutilm on 2026-02-03.
// Modified by Claude Opus 5.5 on 2026-12-15.
//   Android port: acquire failures skip the frame and request a swapchain rebuild.
//

#include <vulkan-helper/util/SwapchainUtils.hpp>


namespace merutilm::vkh {

    void SwapchainUtils::changeFrameIndex(Core &core, uint32_t *frameIndex) {
        ++*frameIndex %= core.getPhysicalDeviceLoader().getMaxFramesInFlight();
    }

    std::optional<uint32_t> SwapchainUtils::begin(WindowContext &wc, const uint32_t frameIndex) {
        const Swapchain &swapchain = wc.getSwapchain();
        const VkDevice device = wc.core.getLogicalDevice().getLogicalDeviceHandle();
        const VkSemaphore imageAvailableSemaphore = wc.getSyncObject().getWaitSemaphore(frameIndex).getSemaphoreHandle();
        const VkSwapchainKHR swapchainHandle = swapchain.getSwapchainHandle();


        if (swapchainHandle == nullptr) {
            return std::nullopt;
        }
        // The fence is reset only after a successful acquire. The original reset it first (waitAndReset); if this
        // frame is then skipped, nothing is ever submitted with that fence, it stays unsignaled, and the next
        // wait() on it blocks forever (frozen app after returning from the background).
        wc.getSyncObject().getFence(frameIndex).wait();

        uint32_t swapchainImageIndex = 0;
        const VkResult result = vkAcquireNextImageKHR(device, swapchainHandle, UINT64_MAX, imageAvailableSemaphore,
                                                      nullptr, &swapchainImageIndex);
        if (result == VK_ERROR_OUT_OF_DATE_KHR || result == VK_ERROR_SURFACE_LOST_KHR) {
            // the swapchain no longer matches the window (rotation, new native window): skip this frame and ask the
            // application to rebuild the swapchain with the current window size
            const auto [w, h] = wc.getWindow()->calcCurrentExtent();
            wc.getWindow()->eventSystem.resize.onResize.invoke(static_cast<int>(w), static_cast<int>(h));
            return std::nullopt;
        }
        if (result != VK_SUCCESS && result != VK_SUBOPTIMAL_KHR) {
            throw exception_invalid_state("Failed to acquire swapchain image! " + std::to_string(result));
        }
        wc.getSyncObject().getFence(frameIndex).reset();
        return swapchainImageIndex;
    }
    void SwapchainUtils::end(WindowContext &wc, const uint32_t frameIndex, uint32_t swapchainImageIndex) {
        VkSwapchainKHR swapchainHandle = wc.getSwapchain().getSwapchainHandle();
        VkSemaphore renderFinishedSemaphore = wc.getSyncObject().getSignalSemaphore(frameIndex).getSemaphoreHandle();
        const VkPresentInfoKHR presentInfo = {.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR,
                                              .pNext = nullptr,
                                              .waitSemaphoreCount = 1,
                                              .pWaitSemaphores = &renderFinishedSemaphore,
                                              .swapchainCount = 1,
                                              .pSwapchains = &swapchainHandle,
                                              .pImageIndices = &swapchainImageIndex,
                                              .pResults = nullptr};

        wc.core.getLogicalDevice().queuePresent(&presentInfo);
    }


} // namespace merutilm::vkh
