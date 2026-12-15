//
// Created by Merutilm on 2026-02-06.
// Modified by Claude Opus 5.5 on 2026-12-15.
//   Android port: ImGui Android backend; swapchain/surface released and recreated around background/foreground.
//


#include <utility>
#include <vulkan-helper/Application.hpp>

#ifdef VKH_USE_IMGUI
#include "imgui.h"
#ifdef __ANDROID__
#include "imgui_impl_android.h"
#else
#include "imgui_impl_glfw.h"
#endif
#include "imgui_impl_vulkan.h"
#endif
#include "vulkan-helper/engine/internal/RCCImGui.hpp"


namespace merutilm::vkh {

    Application::Application(ApplicationCreateInfo applicationCreateInfo,
                             WindowInitializerSettings rootWindowInitializerSettings) :
        applicationCreateInfo(std::move(applicationCreateInfo)),
        rootWindowInitializerSettings(std::move(rootWindowInitializerSettings)) {
        Application::init();
    }

    Application::~Application() { Application::cleanup(); }


    void Application::init() {
        glfwInit();
        glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
        if (!glfwVulkanSupported()) {
            throw exception_init("Vulkan is not supported!");
        }
        engine.emplace(applicationCreateInfo);
        configureRootWindowContext();
    }

    void Application::configureRootWindowContext() {
        rootWindowContext = &engine->attachWindowContext(rootWindowInitializerSettings, 0);
#ifdef __ANDROID__
        // [Android] The native window is destroyed when the app goes to the background. The GLFW shim reports
        // APP_CMD_TERM_WINDOW as "iconified" and the window is gone as soon as this callback returns, so everything
        // that references it must be destroyed here, in this order:
        //   1. wait until the GPU no longer uses the swapchain images,
        //   2. destroy the swapchain (it was created from the surface),
        //   3. destroy the surface.
        // When the app returns, the resize path below creates the surface and the swapchain again.
        rootWindowContext->getWindow()->eventSystem.window.onMinimize.add([this] {
            rootWindowContext->core.getLogicalDevice().waitDeviceIdle();
            rootWindowContext->getSwapchain().release();
            rootWindowContext->getSurface().release();
        });
#endif
    }


#ifdef VKH_USE_IMGUI
    void Application::createImGuiContext(RenderContext *rc) {
        IMGUI_CHECKVERSION();
        ImGui::CreateContext();
        ImGuiIO &io = ImGui::GetIO();
        (void) io;
        io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard; // Enable Keyboard Controls
        io.ConfigFlags |= ImGuiConfigFlags_NavEnableGamepad; // Enable Gamepad Controls

        // Setup Dear ImGui style
        ImGui::StyleColorsDark();
#ifdef __ANDROID__
        // [Android] ImGui's Android backend (display size from the ANativeWindow, touch/key input) replaces the GLFW one.
        ImGui_ImplAndroid_Init(glfwAndroidGetApp()->window);
#else
        ImGui_ImplGlfw_InitForVulkan(rootWindowContext->getWindow()->getWindow(), true);
#endif
        ImGui_ImplVulkan_InitInfo init_info = {
                .ApiVersion = engine->getCore().getInstance().getApplicationCreateInfo().version,
                .Instance = engine->getCore().getInstance().getInstanceHandle(),
                .PhysicalDevice = engine->getCore().getPhysicalDeviceLoader().getPhysicalDeviceHandle(),
                .Device = engine->getCore().getLogicalDevice().getLogicalDeviceHandle(),
                .QueueFamily =
                        *engine->getCore().getPhysicalDeviceLoader().getQueueFamilyIndices().graphicsAndComputeFamily,
                .Queue = engine->getCore().getLogicalDevice().getGraphicsQueue(),
                .DescriptorPool = VK_NULL_HANDLE,
                .DescriptorPoolSize = 1024,
                .MinImageCount = engine->getCore().getPhysicalDeviceLoader().getMaxFramesInFlight(),
                .ImageCount = engine->getCore().getPhysicalDeviceLoader().getMaxFramesInFlight(),
                .PipelineCache = VK_NULL_HANDLE,
                .PipelineInfoMain = {.RenderPass = rc->getRenderPass()->getRenderPassHandle(),
                                     .Subpass = 0,
                                     .MSAASamples = VK_SAMPLE_COUNT_1_BIT,
                                     .ExtraDynamicStates = {},
                                     .PipelineRenderingCreateInfo = {}},
                .UseDynamicRendering = {},
                .Allocator = {},
                .CheckVkResultFn = imguiVkResultConsumer,
                .MinAllocationSize = 0,
                .CustomShaderVertCreateInfo = {},
                .CustomShaderFragCreateInfo = {}};
        ImGui_ImplVulkan_Init(&init_info);
    }
    void Application::imguiVkResultConsumer(const VkResult result) {
        if (result != VK_SUCCESS) {
            throw exception_invalid_state("Failed to render imgui context!");
        }
    }

    void Application::recreateContexts(const VkExtent2D newExtent) {
        if (newExtent.width > 0 && newExtent.height > 0) {
            rootWindowContext->core.getLogicalDevice().waitDeviceIdle();
#ifdef __ANDROID__
            if (rootWindowContext->getSurface().getSurfaceHandle() == nullptr) {
                // [Android] back from the background: the surface was released in onMinimize, so create it from the
                // new ANativeWindow before the swapchain is rebuilt from it.
                rootWindowContext->getSurface().recreate();
                // the ImGui backend keeps a pointer to the (new) native window
                ImGui_ImplAndroid_Shutdown();
                ImGui_ImplAndroid_Init(glfwAndroidGetApp()->window);
            }
#endif
            rootWindowContext->getSwapchain().recreate(newExtent);
            refreshSharedImgContexts(rootWindowContext->getSwapchain().getSwapchainExtent());
            for (const auto &rc: rootWindowContext->getRenderContexts())
                rc->recreate();
            callRenderContextRefreshed();
        }
    }

#endif

    void Application::cleanup() {

#ifdef VKH_USE_IMGUI
        ImGui_ImplVulkan_Shutdown();
#ifdef __ANDROID__
        ImGui_ImplAndroid_Shutdown();
#else
        ImGui_ImplGlfw_Shutdown();
#endif
        ImGui::DestroyContext();
#endif
        renderers.clear();
        engine->detachWindowContext(WC_ROOT);
        rootWindowContext = nullptr;
        engine.reset();
        glfwTerminate();
    }

} // namespace merutilm::vkh
