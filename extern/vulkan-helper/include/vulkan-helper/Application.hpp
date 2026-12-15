//
// Created by Merutilm on 2026-02-06.
// Modified by Claude Opus 5.5 on 2026-12-15.
//   Android port: the shared images are sized from the real swapchain extent.
//

#pragma once


#include "engine/graphics/Renderer.hpp"
#include "handle/EngineHandler.hpp"
namespace merutilm::vkh {


    struct Application : Handler {

        std::optional<Engine> engine = std::nullopt;
        WindowContext *rootWindowContext = nullptr;
        std::vector<std::unique_ptr<Renderer>> renderers;

        ApplicationCreateInfo applicationCreateInfo;
        WindowInitializerSettings rootWindowInitializerSettings;


        static constexpr int WC_ROOT = 0;

        explicit Application(ApplicationCreateInfo applicationCreateInfo, WindowInitializerSettings rootWindowInitializerSettings);

        ~Application() override;

        Application(const Application &) = delete;

        Application(Application &&) = delete;

        Application &operator=(const Application &) = delete;

        Application &operator=(Application &&) = delete;


        template<typename App> requires std::is_base_of_v<Application, App>
        static void start(ApplicationCreateInfo info, WindowInitializerSettings wic) {
            App app(std::move(info), std::move(wic));
            // [Android] Size the shared images from the swapchain that was actually created, not from the requested
            // window size (wic.widthInfo/heightInfo). On Android the system decides the window size: e.g. a Galaxy S21
            // gives 1080x2320 while 1080x1920 was requested. The render passes use framebuffers of the swapchain size,
            // so shared images smaller than that are written out of bounds, which killed the GPU on Mali
            // (VK_ERROR_DEVICE_LOST on the very first frame; found with the validation layer:
            // "framebuffer height 2320 > image height 1920"). On desktop both sizes are equal, so nothing changes.
            app.refreshSharedImgContexts(app.rootWindowContext->getSwapchain().getSwapchainExtent());
            app.registerRenderers();
            app.callRenderContextRefreshed();
            app.addListeners();
            app.start();
        }


        template<typename Rdr, typename... Args>
            requires std::is_constructible_v<Rdr, Args...>
        Rdr *registerRenderer(Args &&...args) {
            return dynamic_cast<Rdr *>(renderers.emplace_back(std::make_unique<Rdr>(std::forward<Args>(args)...)).get());
        }

        virtual void refreshSharedImgContexts(VkExtent2D extent) = 0;

        virtual void registerRenderers() = 0;

        virtual void addListeners() = 0;

        void start() const {

            rootWindowContext->getWindow()->start();
        }

        virtual void recreateContexts(VkExtent2D newExtent);

    protected:


        void init() override;

        void cleanup() override;

#ifdef VKH_USE_IMGUI
        virtual void renderImGui() = 0;

        void createImGuiContext(RenderContext *rc);
#endif
    private:

        void callRenderContextRefreshed() const {
            for (const auto &renderer: renderers) {
                for (const auto &pc: renderer->configurators) {
                    pc->renderContextRefreshed();
                }
            }
        }

        void configureRootWindowContext();

#ifdef VKH_USE_IMGUI
        static void imguiVkResultConsumer(VkResult result);
#endif

    };


} // namespace merutilm::vkh
