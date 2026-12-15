//
// Created by Merutilm on 7/7/26.
// Modified by Claude Opus 5.5 on 2026-12-15.
//   Android port: ImGui Android backend instead of the GLFW backend.
//

#ifdef VKH_USE_IMGUI
#include <vulkan-helper/engine/internal/RendererImGui.hpp>

#ifdef __ANDROID__
#include "imgui_impl_android.h"
#else
#include "imgui_impl_glfw.h"
#endif
#include "imgui_impl_vulkan.h"
#include "vulkan-helper/engine/executor/RenderPassFullscreenRecorder.hpp"
#include "vulkan-helper/engine/internal/RCCImGui.hpp"
#include "vulkan-helper/util/RenderContextUtils.hpp"
namespace merutilm::vkh {


    void RendererImGui::init() {
        imguiRenderContext = RenderContextUtils::attachRenderContext<RCCImGui>(nullptr, configurators, engine, wc,
              [this] { return wc.getSwapchain().getSwapchainExtent(); },
              [this] { return ImageContext::fromSwapchain(wc.core, wc.getSwapchain()); });

    }
    void RendererImGui::cleanup() {

    }
    void RendererImGui::beforeCmdRender() {
        std::scoped_lock lock(engine.getCore().getLogicalDevice().getQueueMutex());
        ImGui_ImplVulkan_NewFrame();
#ifdef __ANDROID__
        ImGui_ImplAndroid_NewFrame();
#else
        ImGui_ImplGlfw_NewFrame();
#endif
        ImGui::NewFrame();
        renderFunc();
        ImGui::Render();
    }
    void RendererImGui::cmdRender(const uint32_t swapchainImageIndex) {
        std::scoped_lock lock(engine.getCore().getLogicalDevice().getQueueMutex());
        ImDrawData* drawData = ImGui::GetDrawData();
        const auto renderPassRecorder = RenderPassFullscreenRecorder(
                wc, *imguiRenderContext, frameIndex, swapchainImageIndex);
        if (drawData) ImGui_ImplVulkan_RenderDrawData(drawData, wc.getCommandBufferGroup().getCommandBuffer(frameIndex).getCommandBufferHandle());
    }
} // namespace merutilm::vkh
#endif