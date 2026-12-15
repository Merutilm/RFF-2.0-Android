//
// Created by Merutilm on 2025-07-09.
// Modified by Claude Opus 5.5 on 2026-12-15.
//   Android port: VK_ERROR_SURFACE_LOST_KHR on present is not fatal.
//

#include <vulkan-helper/base/config.hpp>
#include <vulkan-helper/base/exception.hpp>
#include <vulkan-helper/core/LogicalDevice.hpp>
#include <vulkan-helper/util/Debugger.hpp>
#include <vulkan-helper/util/PhysicalDeviceUtils.hpp>

namespace merutilm::vkh {
    LogicalDevice::LogicalDevice(Instance &instance, PhysicalDeviceLoader &physicalDevice) :
        instance(instance), physicalDevice(physicalDevice) {
        LogicalDevice::init();
    }

    LogicalDevice::~LogicalDevice() { LogicalDevice::cleanup(); }

    void LogicalDevice::queueSubmit(const uint32_t submitCount, const VkSubmitInfo *pSubmits, const VkFence fence) {
        std::scoped_lock lock(queueMutex);
        VkResult result;
        if ((result = vkQueueSubmit(graphicsQueue, submitCount, pSubmits, fence)) != VK_SUCCESS) {
            throw exception_invalid_state("Failed to submit queue! " + std::to_string(result));
        }
    }

    void LogicalDevice::queuePresent(const VkPresentInfoKHR *presentInfo) {
        std::scoped_lock lock(queueMutex);
        const VkResult result = vkQueuePresentKHR(presentQueue, presentInfo);
        // [Android] VK_ERROR_SURFACE_LOST_KHR: the window was destroyed between acquire and present (app sent to the
        // background). Treated like OUT_OF_DATE: this frame is dropped and the swapchain is rebuilt later.
        if (result == VK_SUBOPTIMAL_KHR || result == VK_ERROR_OUT_OF_DATE_KHR || result == VK_ERROR_SURFACE_LOST_KHR) {
            logger::log("warning : the surface is suboptimal or out of date. your window resizing request is so fast!");
        } else if (result != VK_SUCCESS) {
            throw exception_invalid_state("Failed to present queue! " + std::to_string(result));
        }
    }

    void LogicalDevice::waitDeviceIdle() {
        std::scoped_lock lock(queueMutex);
        vkDeviceWaitIdle(logicalDevice);
    }

    void LogicalDevice::init() {
        float queuePriority = 1;
        VkDeviceQueueCreateInfo queueCreateInfo = {
                .sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO,
                .pNext = nullptr,
                .flags = 0,
                .queueFamilyIndex = physicalDevice.getQueueFamilyIndices().graphicsAndComputeFamily.value(),
                .queueCount = 1,
                .pQueuePriorities = &queuePriority,

        };
        const VkDeviceCreateInfo createInfo = {
                .sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,
                .pNext = nullptr,
                .flags = 0,
                .queueCreateInfoCount = 1,
                .pQueueCreateInfos = &queueCreateInfo,
                .enabledLayerCount = config::ENABLE_VALIDATION ? 1 : 0,
                .ppEnabledLayerNames = config::ENABLE_VALIDATION ? &Debugger::VALIDATION_LAYER : nullptr,
                .enabledExtensionCount = static_cast<uint32_t>(instance.getApplicationCreateInfo().deviceExtensions.size()),
                .ppEnabledExtensionNames = instance.getApplicationCreateInfo().deviceExtensions.data(),
                .pEnabledFeatures = &physicalDevice.getPhysicalDeviceFeatures()};

        if (vkCreateDevice(physicalDevice.getPhysicalDeviceHandle(), &createInfo, nullptr, &logicalDevice) !=
            VK_SUCCESS) {
            throw exception_init("failed to create logical device!");
        }
        vkGetDeviceQueue(logicalDevice, physicalDevice.getQueueFamilyIndices().graphicsAndComputeFamily.value(), 0,
                         &graphicsQueue);
        vkGetDeviceQueue(logicalDevice, physicalDevice.getQueueFamilyIndices().presentFamily.value(), 0, &presentQueue);
    }


    void LogicalDevice::cleanup() {
        std::scoped_lock lock(queueMutex);
        vkDeviceWaitIdle(logicalDevice);
        vkDestroyDevice(logicalDevice, nullptr);
    }
} // namespace merutilm::vkh
