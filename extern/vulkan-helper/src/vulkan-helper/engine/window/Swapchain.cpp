//
// Created by Merutilm on 2025-07-09.
// Modified by Claude Opus 5.5 on 2026-12-15.
//   Android port: release(), present mode / transform / composite alpha chosen from what the surface supports.
//

#include <vulkan-helper/engine/window/Swapchain.hpp>

#include <vulkan-helper/base/vkh_base.hpp>
#include <vulkan-helper/util/BufferImageUtils.hpp>

namespace merutilm::vkh {
    Swapchain::Swapchain(Core & core, Surface & surface) : CoreHandler(core), surface(surface) {
        Swapchain::init();
    }

    Swapchain::~Swapchain() {
        Swapchain::cleanup();
    }


    void Swapchain::recreate(const VkExtent2D extent) {
        destroyImageViews();
        oldSwapchain = swapchain;
        createSwapchain(&swapchain, oldSwapchain, extent);
        // after release() there is no old swapchain to retire
        if (oldSwapchain != nullptr) {
            vkDestroySwapchainKHR(core.getLogicalDevice().getLogicalDeviceHandle(), oldSwapchain, nullptr);
        }
        oldSwapchain = nullptr;
        setupSwapchainImages();
    }

    void Swapchain::release() {
        destroyImageViews();
        if (swapchain != nullptr) {
            vkDestroySwapchainKHR(core.getLogicalDevice().getLogicalDeviceHandle(), swapchain, nullptr);
            swapchain = nullptr;
        }
    }


    void Swapchain::init() {
        createSwapchain(&swapchain, nullptr, surface.getTargetWindow()->calcCurrentExtent());
        setupSwapchainImages();
    }


    void Swapchain::updateSwapchainExtent(const VkExtent2D extent) {
        const auto capabilities =
                core.getPhysicalDeviceLoader().populateSurfaceCapabilities(surface.getSurfaceHandle());

        if (capabilities.currentExtent.width == UINT32_MAX) {
            swapchainExtent = extent;
        }else {
            swapchainExtent = capabilities.currentExtent;
        }
    }


    void Swapchain::createSwapchain(VkSwapchainKHR *target, const VkSwapchainKHR old, const VkExtent2D extent) {
        const uint32_t maxFramesInFlight = core.getPhysicalDeviceLoader().getMaxFramesInFlight();
        const auto &[graphicsFamily, presentFamily] = core.getPhysicalDeviceLoader().getQueueFamilyIndices();
        std::array queueFamilyIndices = {graphicsFamily.value(), presentFamily.value()};

        const VkSurfaceCapabilitiesKHR capabilities = core.getPhysicalDeviceLoader().populateSurfaceCapabilities(surface.getSurfaceHandle());
        updateSwapchainExtent(extent);

        // MAILBOX (the original choice) is optional in Vulkan and many Android drivers do not expose it.
        // FIFO is the only mode every implementation must support, so use MAILBOX only when it is listed.
        VkPresentModeKHR presentMode = VK_PRESENT_MODE_FIFO_KHR; // always available
        {
            uint32_t modeCount = 0;
            vkGetPhysicalDeviceSurfacePresentModesKHR(core.getPhysicalDeviceLoader().getPhysicalDeviceHandle(),
                                                      surface.getSurfaceHandle(), &modeCount, nullptr);
            std::vector<VkPresentModeKHR> modes(modeCount);
            vkGetPhysicalDeviceSurfacePresentModesKHR(core.getPhysicalDeviceLoader().getPhysicalDeviceHandle(),
                                                      surface.getSurfaceHandle(), &modeCount, modes.data());
            if (std::ranges::find(modes, VK_PRESENT_MODE_MAILBOX_KHR) != modes.end()) {
                presentMode = VK_PRESENT_MODE_MAILBOX_KHR;
            }
        }
#ifdef __ANDROID__
        // [Android] currentTransform is ROTATE_90/270 when the phone is turned. Using it would require rotating every
        // render pass ourselves (the images would be in display orientation). With IDENTITY the compositor rotates
        // the presented image instead (a little extra work for it), and RFF keeps rendering in window orientation.
        const VkSurfaceTransformFlagBitsKHR preTransform = VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR;
#else
        const VkSurfaceTransformFlagBitsKHR preTransform = capabilities.currentTransform;
#endif
        // OPAQUE is not guaranteed on Android (some drivers only expose INHERIT).
        const VkCompositeAlphaFlagBitsKHR compositeAlpha =
                (capabilities.supportedCompositeAlpha & VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR)
                        ? VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR
                        : VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR;

        if (const VkSwapchainCreateInfoKHR createInfo = {
            .sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR,
            .pNext = nullptr,
            .flags = 0,
            .surface = surface.getSurfaceHandle(),
            .minImageCount = maxFramesInFlight,
            .imageFormat = core.getPhysicalDeviceLoader().getPrimarySurfaceFormat(),
            .imageColorSpace = VK_COLOR_SPACE_SRGB_NONLINEAR_KHR,
            .imageExtent = swapchainExtent,
            .imageArrayLayers = 1,
            .imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT,
            .imageSharingMode = graphicsFamily == presentFamily
                                    ? VK_SHARING_MODE_EXCLUSIVE
                                    : VK_SHARING_MODE_CONCURRENT,
            .queueFamilyIndexCount = graphicsFamily == presentFamily
                                         ? 0
                                         : static_cast<uint32_t>(queueFamilyIndices.size()),
            .pQueueFamilyIndices = graphicsFamily == presentFamily ? nullptr : queueFamilyIndices.data(),
            .preTransform = preTransform,
            .compositeAlpha = compositeAlpha,
            .presentMode = presentMode,
            .clipped = VK_TRUE,
            .oldSwapchain = old
        }; vkCreateSwapchainKHR(core.getLogicalDevice().getLogicalDeviceHandle(), &createInfo, nullptr, target) !=
           VK_SUCCESS) {
            throw exception_init("Failed to create swapchain!");
        }
    }

    void Swapchain::setupSwapchainImages() {
        uint32_t maxFramesInFlight = core.getPhysicalDeviceLoader().getMaxFramesInFlight();
        swapchainImages.resize(maxFramesInFlight);
        swapchainImageViews.resize(maxFramesInFlight);

        vkGetSwapchainImagesKHR(core.getLogicalDevice().getLogicalDeviceHandle(), swapchain, &maxFramesInFlight,
                                swapchainImages.data());


        for (uint32_t i = 0; i < maxFramesInFlight; ++i) {
            BufferImageUtils::createImageView(core.getLogicalDevice().getLogicalDeviceHandle(), swapchainImages[i],
                                         VK_IMAGE_VIEW_TYPE_2D, core.getPhysicalDeviceLoader().getPrimarySurfaceFormat(), &swapchainImageViews[i]);
        }
    }


    void Swapchain::cleanup() { release(); }

    void Swapchain::destroyImageViews() {
        for (auto &view: swapchainImageViews) {
            if (view != nullptr) {
                vkDestroyImageView(core.getLogicalDevice().getLogicalDeviceHandle(), view, nullptr);
                view = nullptr;
            }
        }
    }
}
