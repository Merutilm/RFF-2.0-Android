//
// Created by Merutilm on 2025-08-08.
// Modified by Claude Opus 5.5 on 2026-12-15.
//   Android port: pinch zoom, top-right menu button, translucent Control panel, bottom status bar, system
//   Korean font for ImGui, clarity 0.5 default, R16G16B16A16 format fallback, compute shader availability checks.
//

#include "RFF2.hpp"

#include <ranges>
#include <fstream>
#include <filesystem>
#include <vector>
#include <string>
#include <cstdlib>
#ifdef __ANDROID__
// [Android] A private copy of stb_truetype (the font rasterizer ImGui uses) to check system fonts before handing them
// to ImGui (see canStbReadFont). STBTT_STATIC keeps its symbols local to this file, so they do not clash with ImGui's.
#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_STATIC
#include <stb_truetype.h>
#endif

#include "../algorithm/MB2Locator.hpp"
#include "../io/RFFLocationBinary.hpp"
#include "../io/RFFShaderBinary.hpp"
#include "../preset/calc/approx/ClcApproxPresets.hpp"
#include "../preset/calc/compress/ClcCompressPresets.hpp"
#include "../preset/calc/sync/ClcSyncPresets.hpp"
#include "../preset/render/compute/RndComputePresets.hpp"
#include "../preset/render/display/RndDisplayPresets.hpp"
#include "../preset/shader/bloom/ShdBloomPresets.hpp"
#include "../preset/shader/color/ShdColorPresets.hpp"
#include "../preset/shader/fog/ShdFogPresets.hpp"
#include "../preset/shader/palette/ShdPalettePresets.hpp"
#include "../preset/shader/stripe/ShdStripePresets.hpp"
#include "../preset/shader/surface/ShdSurfacePresets.hpp"
#include "../util/ImGuiUtils.hpp"
#include "../util/Utilities.h"
#include "../vulkan/GPCDownsampleForBlur.hpp"
#include "../vulkan/SharedImageContextIndices.hpp"
#include "../vulkan/desc/SharedDescriptorTemplate.hpp"
#include "FnExplore.hpp"
#include "FnFile.hpp"
#include "FnFractal.hpp"
#include "FnPreset.hpp"
#include "FnRender.hpp"
#include "FnShader.hpp"
#include "FnVideo.hpp"
#include "IOUtilities.h"
#include "imgui.h"
#ifndef __ANDROID__
#include "nfd.hpp"
#endif
// OpenCV is replaced by MiniCV in this fork (there is no OpenCV build for Android): it implements the small
// subset RFF uses (cv::Mat, imread, imwrite, cvtColor).
#include "../util/MiniCV.hpp"
#include "vulkan-helper/engine/executor/ScopedNewCommandBufferExecutor.hpp"
#include "vulkan-helper/engine/window/PlatformWindow.hpp"
#include "vulkan-helper/util/BarrierUtils.hpp"
#include "vulkan-helper/util/BufferImageContextUtils.hpp"


namespace merutilm::rff2 {


    void RFF2::onStart() {
        initialize();
        applyShaderSettings(settings);
        refreshResizeParams(rootWindowContext->getSwapchain().getSwapchainExtent());
        checkBackupLoad();
        requests.requestRecompute();
    }

    void RFF2::initialize() {
        cursorManager = std::make_unique<CursorManager>(rootWindowContext->getWindow()->getWindow());
        multithreadedManager = std::make_unique<MultithreadedRenderManager>(*rootWindowContext);
        computeShaderManager = std::make_unique<ComputeShaderRenderManager>(*rootWindowContext);
        approxTableCache = std::make_unique<ApproxTableBuffer>(engine->getCore());
#ifndef __ANDROID__
        NFD::Init();
#endif
        initImGui();
    }

    void RFF2::onResize(const VkExtent2D newExtent) {
        recreateContexts(newExtent);
        if (newExtent.width > 0 || newExtent.height > 0) {
            engine->getCore().getLogicalDevice().waitDeviceIdle();
            state.cancel();
            refreshResizeParams(newExtent);
            requests.requestRecompute();
            backgroundThreads.notifyAll();
        }
    }


    void RFF2::onQuit() {
        state.cancel();
        renderer = nullptr;
#ifndef __ANDROID__
        NFD::Quit();
#endif
    }


    void RFF2::resolveRequests() {

        if (requests.defaultSettingsRequested) {
            applyDefaultSettings();
            requests.defaultSettingsRequested.exchange(false);
            backgroundThreads.notifyAll();
        }

        if (requests.shaderRequested) {
            applyShaderSettings(settings);
            requests.shaderRequested.exchange(false);
            backgroundThreads.notifyAll();
        }

        {
            std::scoped_lock lock2(requests.resizeMutex);
            if (requests.resizeRequested.exchange(false)) {
                onResize(requests.resizeRequestedExtent);
                backgroundThreads.notifyAll();
            }
        }
        {
            std::scoped_lock lock2(requests.createImageMutex);
            if (requests.createImageRequested.exchange(false)) {
                applyCreateImage();
                backgroundThreads.notifyAll();
            }
        }
        bool doRecompute;
        RecomputeMode recomputeMode;
        {
            std::scoped_lock lock2(requests.recomputeMutex);
            auto expected = ComputeState::REQUESTED;
            doRecompute = requests.recomputeRequestedState.compare_exchange_weak(expected, ComputeState::RUNNING);
            recomputeMode = requests.recomputeMode;
        }
        if (doRecompute) {
            recomputeThreaded(recomputeMode);
            // it is threaded, do not notify
        }
    }
    RFFResult RFF2::createAppropriateRenderData(const bool computeShader, const double logZoomTest,
                                                const double startTime, const FractalSettings &frt, const dex dcMax,
                                                const int64_t exp10, const size_t refInitialCapacity) {
        if (computeShader) {
            if (logZoomTest > Constants::Fractal::COMPUTESHADER_ZOOM_THRESHOLD) {
                return FexMB2RenderData::createRenderData(state, frt, computeShader, *approxTableCache, dcMax, exp10,
                                                          refInitialCapacity, getFnRefCalc(startTime),
                                                          getFnCreatingTable(startTime), renderData);
            } else {
                return FloatMB2RenderData::createRenderData(state, frt, computeShader, *approxTableCache, dcMax, exp10,
                                                            refInitialCapacity, getFnRefCalc(startTime),
                                                            getFnCreatingTable(startTime), renderData);
            }
        } else {
            if (logZoomTest > Constants::Fractal::MULTITHREAD_ZOOM_THRESHOLD) {
                return DexMB2RenderData::createRenderData(state, frt, computeShader, *approxTableCache, dcMax, exp10,
                                                          refInitialCapacity, getFnRefCalc(startTime),
                                                          getFnCreatingTable(startTime), renderData);
            } else {
                return DoubleMB2RenderData::createRenderData(state, frt, computeShader, *approxTableCache, dcMax, exp10,
                                                             refInitialCapacity, getFnRefCalc(startTime),
                                                             getFnCreatingTable(startTime), renderData);
            }
        }
    }


    void RFF2::updateMouseInteraction() {
        double mdx;
        double mdy;
        glfwGetCursorPos(rootWindowContext->getWindow()->getWindow(), &mdx, &mdy);
        const auto mx = static_cast<int>(mdx);
        const auto my = static_cast<int>(mdy);
        const uint16_t x = getMouseXOnIterationBuffer(mx);
        const uint16_t y = getMouseYOnIterationBuffer(my);
        if (renderer->visibleIterationBufferData == nullptr || x >= getIterationBufferWidth() ||
            y >= getIterationBufferHeight()) {
            return;
        }
        const auto it = (*renderer->visibleIterationBufferData)(x, y);
        setStatusMessage(Constants::Status::ITERATION_STATUS,
                         std::format("Iterations : {}", Utilities::numToString(rff_math::exp10(it))));
    }

    void RFF2::update() {
        updateMouseInteraction();
        resolveRequests();
        invokeUpdaters();
        renderer->render();
    }


    Settings RFF2::genDefaultSettings() {
#ifndef NDEBUG
        return Settings{.file = {.autoSaveBackup = true},
                        .fractal =
                                FractalSettings{.general = {.bailout = 2.1f, .logZoom = 2, .threads = 1},
                                                .reference =
                                                        {
                                                                .center = fixed_point_complex(
                                                                        "-0.85", "0", Perturbator::logZoomToExp10(2)),
                                                                .useParallelRefCalculation = false,
                                                                .sync = ClcSyncPresets::Fast().genRefSync(),
                                                                .compression = {.minCompressSize = 0,
                                                                                .compressionThresholdPower = 0},
                                                                .reuse = false,
                                                                .useFixedPrecision = false,
                                                                .partitionSize = 512,
                                                                .fixedPrecisionNeg = 1,
                                                        },
                                                .mpa = ClcApproxPresets::UltraFast().genMPA(),
                                                .perturbation = {.logMaxIteration = 3,
                                                                 .smoothIteration = true,
                                                                 .autoMaxIteration = true,
                                                                 .interiorDetectRadiusPower = 9,
                                                                 .autoIterationMultiplier = 100,
                                                                 .absoluteIterationMode = false},
                                                .hnre = {.hnrePeriodRequests = {},
                                                         .hnreRadiusThresholdPower = 0,
                                                         .hnreMaxIterationMultiplier = 100}},
                        .render = {.display = RndDisplayPresets::Low().genDisplay(),
                                   .computeShader = RndComputePresets::None().genComputeShader()},
                        .shader = {.palette = ShdPalettePresets::LongRandom64().genPalette(),
                                   .stripe = ShdStripePresets::Disabled().genStripe(),
                                   .surface = ShdSurfacePresets::Disabled().genSurface(),
                                   .color = ShdColorPresets::Disabled().genColor(),
                                   .fog = ShdFogPresets::Disabled().genFog(),
                                   .bloom = ShdBloomPresets::Disabled().genBloom(),
                                   .noiseReduction = {true, 2, 0.1f},
                                   .fractal3D = {false, 85, 0, 1, 0, 10.f}},
                        .video = {.data = {.defaultZoomIncrement = 2, .isStatic = false},
                                  .animation = {.overZoom = 2, .showText = true, .mps = 1},
                                  .exportation = {.fps = 60, .bitrate = 9000}},
                        .explore = {.autoMoveCursorToCenter = false, .locator = {.burst = false}}};
#else
        return Settings{
                .file = {.autoSaveBackup = true},
                .fractal = FractalSettings{.general = {.bailout = 2.1f,
                                                       .logZoom = 2,
                                                       .threads = std::thread::hardware_concurrency() - 1},
                                           .reference =
                                                   {
                                                           .center = fixed_point_complex(
                                                                   "-0.85", "0", Perturbator::logZoomToExp10(2)),
                                                           .useParallelRefCalculation = false,
                                                           .sync = ClcSyncPresets::Fast().genRefSync(),
                                                           .compression = ClcCompressPresets::None().genRefComp(),
                                                           .reuse = false,
                                                           .useFixedPrecision = false,
                                                           .partitionSize = 512,
                                                           .fixedPrecisionNeg = 1,
                                                   },
                                           .mpa = ClcApproxPresets::UltraFast().genMPA(),
                                           .perturbation = {.logMaxIteration = 3,
                                                            .smoothIteration = true,
                                                            .autoMaxIteration = true,
                                                            .interiorDetectRadiusPower = 9,
                                                            .autoIterationMultiplier = 100,
                                                            .absoluteIterationMode = false},
                                           .hnre = {.hnrePeriodRequests = {},
                                                    .hnreRadiusThresholdPower = 0,
                                                    .hnreMaxIterationMultiplier = 100}},
#ifdef __ANDROID__
                // [Android] clarity 0.5 by default: the iteration buffer is rendered at half the screen resolution
                // (clarityMultiplier scales the internal image extent), which keeps exploration fluid on phones.
                .render = {.display = RndDisplayPresets::Medium().genDisplay(),
#else
                .render = {.display = RndDisplayPresets::High().genDisplay(),
#endif
                           .computeShader = RndComputePresets::None().genComputeShader()},
                .shader = {.palette = ShdPalettePresets::LongRandom64().genPalette(),
                           .stripe = ShdStripePresets::Disabled().genStripe(),
                           .surface = ShdSurfacePresets::Disabled().genSurface(),
                           .color = ShdColorPresets::Disabled().genColor(),
                           .fog = ShdFogPresets::Disabled().genFog(),
                           .bloom = ShdBloomPresets::Disabled().genBloom(),
                           .noiseReduction = {.use = true, .similarCountThreshold = 2, .differenceThreshold = 0.1f},
                           .fractal3D = {.use = false,
                                         .altitude = 85,
                                         .rotation = 0,
                                         .distance = 1,
                                         .baseIteration = 0,
                                         .depthDivisor = 10.f}

                },
                .video = {.data = {.defaultZoomIncrement = 2, .isStatic = false},
                          .animation = {.overZoom = 2, .showText = true, .mps = 1},
                          .exportation = {.fps = 60, .bitrate = 9000}},
                .explore = {.autoMoveCursorToCenter = false, .locator = {.burst = false}}};
#endif
    }

    complex<dex> RFF2::offsetConversion(const double logZoom, const float clarityMultiplier, const int px,
                                        const int py) const {
        const double bufOffX = static_cast<double>(px) - static_cast<double>(getIterationBufferWidth()) / 2.0;
        const double bufOffY = static_cast<double>(py) - static_cast<double>(getIterationBufferHeight()) / 2.0;
        return complex{.re = dex(bufOffX), .im = dex(bufOffY)} / rff_math::exp10(logZoom) / dex(clarityMultiplier);
    }

    std::array<int, 2> RFF2::iterationBufferConversion(const double logZoom, const float clarityMultiplier,
                                                       const complex<dex> &offset) const {
        const auto [re, im] = static_cast<complex<double>>(offset * dex(clarityMultiplier) * rff_math::exp10(logZoom));

        const auto px = static_cast<int>((re < 0 ? std::round(re) : std::ceil(re)) + getIterationBufferWidth() / 2.0);
        const auto py = static_cast<int>((im < 0 ? std::round(im) : std::ceil(im)) + getIterationBufferHeight() / 2.0);
        return {px, py};
    }

    void RFF2::moveCursor(const int px, const int py) const {
        const auto mx = static_cast<int>(static_cast<float>(px) / settings.render.display.clarityMultiplier);
        const auto my = static_cast<int>(static_cast<float>(py) / settings.render.display.clarityMultiplier);
        glfwSetCursorPos(rootWindowContext->getWindow()->getWindow(), mx,
                         rootWindowContext->getSwapchain().getSwapchainExtent().height - my);
    }

    uint16_t RFF2::calcIterationBufferWidth(const Settings &s) const {
        const float multiplier = s.render.display.clarityMultiplier;
        return static_cast<uint16_t>(static_cast<float>(rootWindowContext->getSwapchain().getSwapchainExtent().width) *
                                     multiplier);
    }

    uint16_t RFF2::calcIterationBufferHeight(const Settings &s) const {
        const float multiplier = s.render.display.clarityMultiplier;
        return static_cast<uint16_t>(static_cast<float>(rootWindowContext->getSwapchain().getSwapchainExtent().height) *
                                     multiplier);
    }

    uint16_t RFF2::getIterationBufferWidth() const { return renderer->visibleIterationBufferData->getWidth(); }

    uint16_t RFF2::getIterationBufferHeight() const { return renderer->visibleIterationBufferData->getHeight(); }


    void RFF2::addListeners() {
        auto &eventSystem = rootWindowContext->getWindow()->eventSystem;

        eventSystem.applicationLifecycle.onUpdate.add([this] { update(); });

        eventSystem.resize.onResize.add([this](const int w, const int h) {
            const auto extent = VkExtent2D{.width = static_cast<uint32_t>(w), .height = static_cast<uint32_t>(h)};
            requests.requestResize(extent);
        });

        eventSystem.applicationLifecycle.onStart.add([this] { onStart(); });

        eventSystem.applicationLifecycle.onQuit.add([this] {
            rootWindowContext->core.getLogicalDevice().waitDeviceIdle();
            onQuit();
        });


        eventSystem.mouse.onMouseEnter.add(
                [this] { glfwSetCursor(cursorManager->window, cursorManager->crosshairCursor); });
        eventSystem.mouse.onMouseExit.add([this] { glfwSetCursor(cursorManager->window, nullptr); });

        eventSystem.mouseDrag.onMouseDrag.add(
                [this](const int mb, const int mx, const int my, const int mdx, const int mdy) {
                    const int16_t x = getMouseXOnIterationBuffer(mx);
                    const int16_t y = getMouseYOnIterationBuffer(my);
                    const auto dx = static_cast<int16_t>(getMouseXOnIterationBuffer(mx - mdx) - x);
                    const auto dy = static_cast<int16_t>(getMouseYOnIterationBuffer(my - mdy) - y);
                    const auto dxr = -static_cast<float>(dx) / static_cast<float>(getIterationBufferWidth());
                    const auto dyr = static_cast<float>(dy) / static_cast<float>(getIterationBufferHeight());
                    const auto dz = pow(10.0f, -zoomAnimationInfo.targetLogZoomOffsetAim);

                    updateFractalFrame = false;
                    zoomAnimationInfo.startDrag(glm::vec2{dxr * dz, dyr * dz});

                    if (mb == GLFW_MOUSE_BUTTON_LEFT) {
                        const float m = settings.render.display.clarityMultiplier;
                        const double logZoom = settings.fractal.general.logZoom;
                        const int64_t exp10 = Perturbator::getExp10WithSettings(settings.fractal.reference, logZoom);

                        fixed_point_complex &center = settings.fractal.reference.center;
                        center.set_exp10(exp10);
                        dex zoom = rff_math::exp10(logZoom);
                        const fixed_point_complex add(dex(static_cast<double>(dx) / m) / zoom,
                                                      dex(static_cast<double>(dy) / m) / zoom, exp10);
                        fixed_point_complex::add(center, center, add);
                    }
                });
        eventSystem.mouseDrag.onMouseDragEnd.add([this](const int mb, const int, const int) {
            if (mb == GLFW_MOUSE_BUTTON_LEFT) {
                updateFractalFrame = false;
                zoomAnimationInfo.endDrag();
                requests.requestRecompute();
            }
        });
        // [Android] Pinch zoom. `scale` is the finger-distance ratio since the previous pinch event and RFF's zoom is
        // stored as log10, so log10(scale) is exactly the zoom increment: fingers twice as far apart -> +0.301 =
        // 2x zoom, just as a mouse wheel step adds a fixed log10 increment. The zoom center is the midpoint of the
        // fingers (like the cursor for the wheel). The increment is clamped so the zoom never goes below ZOOM_MIN,
        // and tiny steps are ignored so that a resting pinch does not restart the render every frame.
        eventSystem.mouseWheel.onPinch.add([this](const float scale, const int px, const int py) {
            double inc = std::log10(static_cast<double>(scale));
            const double cur = std::max(Constants::Fractal::ZOOM_MIN, settings.fractal.general.logZoom);
            if (cur + inc < Constants::Fractal::ZOOM_MIN) {
                inc = Constants::Fractal::ZOOM_MIN - cur;
            }
            if (std::abs(inc) < 1e-6) {
                return;
            }
            zoom(getMouseXOnIterationBuffer(px), getMouseYOnIterationBuffer(py), inc);
        });
        eventSystem.mouseWheel.onMouseScroll.add([this](const int value) {
            settings.fractal.general.logZoom = std::max(Constants::Fractal::ZOOM_MIN, settings.fractal.general.logZoom);
            double mdx;
            double mdy;
            glfwGetCursorPos(rootWindowContext->getWindow()->getWindow(), &mdx, &mdy);
            const auto mx = static_cast<int>(mdx);
            const auto my = static_cast<int>(mdy);
            const int16_t mix = getMouseXOnIterationBuffer(mx);
            const int16_t miy = getMouseYOnIterationBuffer(my);
            zoom(mix, miy, value > 0 ? Constants::Fractal::ZOOM_INTERVAL : -Constants::Fractal::ZOOM_INTERVAL);
        });
    }


    void RFF2::zoom(const int16_t px, const int16_t py, const double logIncrement) {

        settings.fractal.general.logZoom = std::max(Constants::Fractal::ZOOM_MIN, settings.fractal.general.logZoom);
        const int16_t mix = px;
        const int16_t miy = py;
        const auto mxr = static_cast<float>(mix) / static_cast<float>(getIterationBufferWidth()) - 0.5f;
        const auto myr = static_cast<float>(miy) / static_cast<float>(getIterationBufferHeight()) - 0.5f;
        const auto dz = pow(10.0f, -zoomAnimationInfo.targetLogZoomOffsetAim);

        const auto [re, im] =
                offsetConversion(settings.fractal.general.logZoom, settings.render.display.clarityMultiplier, mix, miy);
        double &logZoom = settings.fractal.general.logZoom;
        fixed_point_complex &center = settings.fractal.reference.center;
        const int64_t exp10 = Perturbator::getExp10WithSettings(settings.fractal.reference, logZoom);
        center.set_exp10(exp10);

        const double mz = pow(10.0, -logIncrement);
        logZoom += logIncrement;
        const fixed_point_complex add(re * dex(1 - mz), im * dex(1 - mz), exp10);
        fixed_point_complex::add(center, center, add);

        zoomAnimationInfo.changeZoomAim(logIncrement, glm::vec2{mxr * dz * (mz - 1), myr * dz * (1 - mz)});
        requests.requestRecompute();
    }


    void RFF2::applyDefaultSettings() {
        rootWindowContext->core.getLogicalDevice().waitDeviceIdle();
        settings = genDefaultSettings();
    }


    void RFF2::applyCreateImage() {
        const uint32_t frameIndex = renderer->getFrameIndex();
        rootWindowContext->getSyncObject().getFence(frameIndex).wait();

        if (requests.createImageRequestedFilename.empty()) {
            const auto path = IOUtilities::ioFileDialog(Constants::File::DESC_IMAGE, IOUtilities::SAVE_FILE,
                                                        Constants::File::EXT_IMAGE);

            if (path == nullptr)
                return;

            requests.createImageRequestedFilename = path->string();
        }
        const auto &imgCtx = rootWindowContext->getSharedImageContext().getImageContextMF(
                SharedImageContextIndices::MF_MAIN_RENDER_IMAGE_SECONDARY)[frameIndex];

        vkh::BufferContext bufCtx = vkh::BufferContext::createContext(
                rootWindowContext->core,
                {
                        .size = imgCtx.capacity,
                        .usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                        .properties = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                });
        vkh::BufferContext::mapMemory(rootWindowContext->core, bufCtx);
        // NEW COMMAND BUFFER
        {
            const auto executor =
                    vkh::ScopedNewCommandBufferExecutor(rootWindowContext->core, rootWindowContext->getCommandPool());
            vkh::BarrierUtils::cmdImageMemoryBarrier(
                    executor.getCommandBuffer().getCommandBufferHandle(), imgCtx.image, VK_ACCESS_SHADER_WRITE_BIT,
                    VK_ACCESS_TRANSFER_READ_BIT, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                    VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, 0, 1, VK_IMAGE_ASPECT_COLOR_BIT,
                    VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
            vkh::BufferImageContextUtils::cmdCopyImageToBuffer(executor.getCommandBuffer(), imgCtx, bufCtx);
        }
        vkh::BufferContext::unmapMemory(rootWindowContext->core, bufCtx);

        auto img = cv::Mat(static_cast<int>(imgCtx.extent.height), static_cast<int>(imgCtx.extent.width), CV_16UC4,
                           bufCtx.mappedMemory);
        cv::cvtColor(img, img, cv::COLOR_RGBA2BGRA);
        cv::imwrite(requests.createImageRequestedFilename, img);
        vkh::BufferContext::destroyContext(rootWindowContext->core, bufCtx);
    }

    void RFF2::invokeUpdaters() {
        static double time = rootWindowContext->getWindow()->getTime();
        const double t = rootWindowContext->getWindow()->getTime();
        const double dt = t - time;
        time = t;

        if (updateFractalFrame && !zoomAnimationInfo.animationReserved && !zoomAnimationInfo.dragging) {
            renderer->updateStagingBuffer |= renderer->visibleIterationBufferData->fill();

            if (recomputeFirstRefresh) {
                recomputeFirstRefresh = false;
                loadSnapshot();
            }

            renderer->descriptorStorage->iteration->applyLogMaxIteration();
            zoomAnimationInfo.reset();
        }

        zoomAnimationInfo.update(dt);

        renderer->descriptorStorage->smoothZoom->set(zoomAnimationInfo.targetMouseDragOffset +
                                                             zoomAnimationInfo.targetMouseZoomOffset,
                                                     zoomAnimationInfo.targetLogZoomOffset);
    }

    void RFF2::applyShaderSettings(const Settings &s) const {
        using namespace SharedDescriptorTemplate;
        vkh::Core &core = rootWindowContext->core;
        core.getLogicalDevice().waitDeviceIdle();

        renderer->descriptorStorage->palette->set(s.shader.palette);
        renderer->descriptorStorage->stripe->set(s.shader.stripe);
        renderer->descriptorStorage->color->set(s.shader.color);
        renderer->descriptorStorage->fog->set(s.shader.fog);
        renderer->descriptorStorage->bloom->set(s.shader.bloom);
        renderer->descriptorStorage->noiseReduction->set(s.shader.noiseReduction);
#ifdef USE_EXPERIMENTAL_3D
        renderer->descriptorStorage->camera3d->set(s.shader.fractal3D);
        renderer->descriptorStorage->fractal3d->set(s.shader.fractal3D);
#endif
    }

    void RFF2::refreshResizeParams(const VkExtent2D swapchainExtent) const {
        const uint16_t iw = calcIterationBufferWidth(settings);
        const uint16_t ih = calcIterationBufferHeight(settings);
        const auto &[dWidth, dHeight] =
                RendererUtils::getBlurredImageExtent(swapchainExtent, settings.render.display.clarityMultiplier);
        const auto &[sWidth, sHeight] = rootWindowContext->getSwapchain().getSwapchainExtent();

        // shared
        renderer->descriptorStorage->batchResult->resizeBatchResultBuffer(rootWindowContext->getCommandPool(), iw, ih);
        renderer->descriptorStorage->iteration->resetIterationBuffer(rootWindowContext->getCommandPool(), iw, ih);
        renderer->descriptorStorage->iterationSnapshot->resetIterationBuffer(rootWindowContext->getCommandPool(), iw,
                                                                             ih);

        // unique
        renderer->rccDownsample->downsample->setRescaledResolution(GPCDownsampleForBlur::DESC_INDEX_RESAMPLE_IMAGE_FOG,
                                                                   {dWidth, dHeight});
        renderer->rccDownsample->downsample->setRescaledResolution(
                GPCDownsampleForBlur::DESC_INDEX_RESAMPLE_IMAGE_BLOOM, {dWidth, dHeight});
        renderer->rccPresentPrepare->resample->setRescaledResolution({sWidth, sHeight});


#ifdef USE_EXPERIMENTAL_3D
        renderer->rg1->fractal3d->resetPiplineVI(iw, ih);
#endif
        // the compute pipelines are not created on GPUs without Float64/Int64 (null pointers, see RFF2Renderer)
        if (isComputeShaderAvailable()) {
            renderer->computeIterateFloat->setExtent({.width = iw, .height = ih});
            renderer->computeIterateFex->setExtent({.width = iw, .height = ih});
            renderer->computeIgnoreIsolated->setExtent({.width = iw, .height = ih});
        }

        renderer->visibleIterationBufferData = std::make_unique<GraphicsMatrixBuffer<double>>(
                rootWindowContext->core, iw, ih, VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT |
                        VK_MEMORY_PROPERTY_HOST_CACHED_BIT);
        renderer->updateStagingBuffer = true;
    }

    void RFF2::registerRenderers() {
        renderer = registerRenderer<RFF2Renderer>(*engine, *rootWindowContext, settings, zoomAnimationInfo,
                                                  [this] { renderImGui(); });
        createImGuiContext(renderer->imguiRenderContext);
    }

#ifdef __ANDROID__
    // Checks that stb_truetype (which ImGui uses) can open the font at this TTC index and that it has Hangul + Latin.
    // Why: some system fonts (e.g. certain CFF/TTC faces on Samsung firmware) load "successfully" in ImGui but give
    // empty glyph outlines, so every text in the UI disappeared. Parsing the font and decoding two real glyph
    // outlines here first lets such fonts be skipped and the next candidate tried.
    static bool canStbReadFont(const std::string &file, const int index) {
        std::ifstream in(file, std::ios::binary);
        if (!in) return false;
        const std::vector<unsigned char> data((std::istreambuf_iterator(in)), {});
        if (data.empty()) return false;
        const int offset = stbtt_GetFontOffsetForIndex(data.data(), index);
        if (offset < 0) return false;
        stbtt_fontinfo info;
        if (!stbtt_InitFont(&info, data.data(), offset)) return false;
        // the glyphs must exist and their outlines must be readable (non-empty shapes)
        for (const int cp : {0xAC00, 0x41}) {
            const int g = stbtt_FindGlyphIndex(&info, cp);
            if (g == 0) return false;
            stbtt_vertex *v = nullptr;
            const int n = stbtt_GetGlyphShape(&info, g, &v);
            stbtt_FreeShape(&info, v);
            if (n <= 0) return false;
        }
        return true;
    }

    // Parses /system/etc/fonts.xml (+ vendor customization files) for a family whose lang contains "ko".
    // Returns candidate (file, ttc index) pairs, regular weight first.
    // fonts.xml is the system's own font configuration (readable by every app). It is parsed with plain string
    // search because only <family lang="..."> and its <font weight=".." index="..">file</font> children matter.
    // The fonts are not bundled in the APK: the phone's own Korean font is used, as requested.
    static std::vector<std::pair<std::string, int>> findAndroidSystemKoreanFonts() {
        std::vector<std::pair<std::string, int>> result;
        const auto addIfExists = [&result](const std::string &file, int index) {
            for (const char *dir : {"/system/fonts/", "/product/fonts/", "/system/product/fonts/"}) {
                const std::string p = std::string(dir) + file;
                if (std::filesystem::exists(p)) {
                    result.emplace_back(p, index);
                    return;
                }
            }
        };
        for (const char *xml : {"/system/etc/fonts.xml", "/system/etc/font_fallback.xml",
                                "/product/etc/fonts_customization.xml"}) {
            std::ifstream in(xml);
            if (!in) continue;
            const std::string text((std::istreambuf_iterator(in)), {});
            size_t pos = 0;
            while ((pos = text.find("<family", pos)) != std::string::npos) {
                const size_t headEnd = text.find('>', pos);
                const size_t end = text.find("</family>", pos);
                if (headEnd == std::string::npos || end == std::string::npos) break;
                const std::string head = text.substr(pos, headEnd - pos);
                const size_t langPos = head.find("lang=\"");
                const bool korean = langPos != std::string::npos &&
                                    head.substr(langPos, head.find('"', langPos + 6) - langPos).find("ko") != std::string::npos;
                if (korean) {
                    std::vector<std::pair<std::string, int>> fonts;
                    size_t f = headEnd;
                    while ((f = text.find("<font", f)) != std::string::npos && f < end) {
                        const size_t tagEnd = text.find('>', f);
                        const size_t close = text.find("</font>", tagEnd);
                        if (tagEnd == std::string::npos || close == std::string::npos) break;
                        const std::string tag = text.substr(f, tagEnd - f);
                        std::string file = text.substr(tagEnd + 1, close - tagEnd - 1);
                        file.erase(0, file.find_first_not_of(" \t\r\n"));
                        if (const size_t lt = file.find('<'); lt != std::string::npos) file.erase(lt);
                        file.erase(file.find_last_not_of(" \t\r\n") + 1);
                        int index = 0;
                        if (const size_t ip = tag.find("index=\""); ip != std::string::npos)
                            index = std::atoi(tag.c_str() + ip + 7);
                        const bool regular = tag.find("weight=\"400\"") != std::string::npos &&
                                             tag.find("italic") == std::string::npos;
                        if (regular) fonts.insert(fonts.begin(), {file, index});
                        else fonts.emplace_back(file, index);
                        f = close;
                    }
                    for (const auto &[file, index] : fonts) addIfExists(file, index);
                }
                pos = end;
            }
        }
        // common fallbacks
        addIfExists("NotoSansCJK-Regular.ttc", 1);
        addIfExists("NotoSansKR-Regular.otf", 0);
        return result;
    }
#endif

    void RFF2::initImGui() {

        const ImGuiIO &io = ImGui::GetIO();
        const std::filesystem::path path =
                vkh::ExecutableUtils::getExecutableDirectory() / ".." / "res" / "IBMPlexSansKR-Medium.ttf";
#ifdef __ANDROID__
        // Use the phone's own Korean system font. Every candidate is verified by actually building the atlas and
        // looking up Hangul + Latin glyphs (stb_truetype cannot read every system font / TTC index).
        const float density = glfwAndroidGetDensityScale();
        const auto tryFont = [&io, density](const std::string &file, const int index) {
            if (!canStbReadFont(file, index)) {
                vkh::logger::log("ImGui font candidate {} (index {}): unreadable", file, index);
                return false;
            }
            io.Fonts->Clear();
            ImFontConfig cfg;
            cfg.FontNo = index;
            ImFont *f = io.Fonts->AddFontFromFileTTF(file.c_str(), 15.0f * density, &cfg, io.Fonts->GetGlyphRangesKorean());
            const bool ok = f != nullptr;
            vkh::logger::log("ImGui font candidate {} (index {}): {}", file, index, ok ? "OK" : "rejected");
            return ok;
        };
        bool fontOk = false;
        for (const auto &[file, index] : findAndroidSystemKoreanFonts()) {
            if ((fontOk = tryFont(file, index))) break;
        }
        if (!fontOk && std::filesystem::exists(path)) fontOk = tryFont(path.string(), 0);
        if (!fontOk) {
            vkh::logger::log_err_silent("No usable Korean font, using the ImGui default font");
            io.Fonts->Clear();
            ImFontConfig cfg;
            cfg.SizePixels = 13.0f * density;
            io.Fonts->AddFontDefault(&cfg);
        }
#else
        io.Fonts->AddFontFromFileTTF(path.string().data(), 20.0f, nullptr, io.Fonts->GetGlyphRangesKorean());
#endif

        ImGuiStyle &style = ImGui::GetStyle();

        style.Colors[ImGuiCol_FrameBg] = ImVec4(0.13f, 0.14f, 0.16f, 1.0f);
        style.Colors[ImGuiCol_FrameBgHovered] = ImVec4(0.21f, 0.23f, 0.26f, 1.0f);
        style.Colors[ImGuiCol_FrameBgActive] = ImVec4(0.28f, 0.30f, 0.33f, 1.0f);

        style.Colors[ImGuiCol_WindowBg] = ImVec4(0.06f, 0.07f, 0.09f, 1.0f);
        style.Colors[ImGuiCol_TitleBg] = ImVec4(0.06f, 0.07f, 0.08f, 1.0f);
        style.Colors[ImGuiCol_TitleBgActive] = ImVec4(0.12f, 0.14f, 0.18f, 1.0f);
        style.Colors[ImGuiCol_Border] = ImVec4(0.21f, 0.23f, 0.26f, 1.0f);
        style.Colors[ImGuiCol_Button] = ImVec4(0.21f, 0.23f, 0.26f, 1.0f);
        style.Colors[ImGuiCol_ButtonHovered] = ImVec4(0.25f, 0.27f, 0.3f, 1.0f);
        style.Colors[ImGuiCol_ButtonActive] = ImVec4(0.16f, 0.17f, 0.19f, 1.0f);
        style.Colors[ImGuiCol_SliderGrab] = ImVec4(0.24f, 0.50f, 0.95f, 1.0f);
        style.Colors[ImGuiCol_SliderGrabActive] = ImVec4(0.34f, 0.60f, 1.00f, 1.0f);
        style.Colors[ImGuiCol_CheckMark] = ImVec4(0.24f, 0.50f, 0.95f, 1.0f);

        style.Colors[ImGuiCol_Tab] = ImVec4(0.18f, 0.18f, 0.20f, 1.0f);
        style.Colors[ImGuiCol_TabHovered] = ImVec4(0.24f, 0.50f, 0.95f, 1.0f);
        style.Colors[ImGuiCol_TabSelected] = ImVec4(0.24f, 0.50f, 0.95f, 1.0f);
        style.Colors[ImGuiCol_TabDimmed] = ImVec4(0.16f, 0.16f, 0.17f, 1.0f);
        style.Colors[ImGuiCol_TabDimmedSelected] = ImVec4(0.20f, 0.20f, 0.22f, 1.0f);

        style.WindowRounding = 8.0f;
        style.ChildRounding = 4.0f;
        style.FrameRounding = 6.0f;
        style.GrabRounding = 6.0f;
        style.PopupRounding = 8.0f;
        style.TabRounding = 6.0f;
        style.ScrollbarRounding = 8.0f;

        style.FrameBorderSize = 0.0f;
        style.WindowBorderSize = 0.0f;
        style.ChildBorderSize = 0.0f;

#ifdef __ANDROID__
        // [Android] Touch friendly sizes: everything is multiplied by the display density (1.0 = 160 dpi), so touch
        // targets have the same physical size on every phone. Panels are translucent black (the fractal stays
        // visible behind the settings), as requested for the mobile UI.
        style.FramePadding = ImVec2(10.0f * density * 0.5f, 8.0f * density * 0.5f);
        style.ItemSpacing = ImVec2(8.0f * density * 0.5f, 8.0f * density * 0.5f);
        style.ItemInnerSpacing = ImVec2(6.0f * density * 0.5f, 6.0f * density * 0.5f);
        style.ScrollbarSize = 14.0f * density;
        style.GrabMinSize = 14.0f * density;
        style.TouchExtraPadding = ImVec2(4.0f * density, 4.0f * density);
        style.WindowRounding = 10.0f * density * 0.5f;
        style.Colors[ImGuiCol_WindowBg] = ImVec4(0.0f, 0.0f, 0.0f, 0.72f);
        style.Colors[ImGuiCol_PopupBg] = ImVec4(0.0f, 0.0f, 0.0f, 0.88f);
        style.Colors[ImGuiCol_ChildBg] = ImVec4(0.0f, 0.0f, 0.0f, 0.0f);
        style.Colors[ImGuiCol_FrameBg] = ImVec4(1.0f, 1.0f, 1.0f, 0.10f);
        style.Colors[ImGuiCol_FrameBgHovered] = ImVec4(1.0f, 1.0f, 1.0f, 0.16f);
        style.Colors[ImGuiCol_FrameBgActive] = ImVec4(1.0f, 1.0f, 1.0f, 0.22f);
        style.Colors[ImGuiCol_Button] = ImVec4(1.0f, 1.0f, 1.0f, 0.14f);
        style.Colors[ImGuiCol_ButtonHovered] = ImVec4(1.0f, 1.0f, 1.0f, 0.20f);
        style.Colors[ImGuiCol_ButtonActive] = ImVec4(1.0f, 1.0f, 1.0f, 0.28f);
        style.Colors[ImGuiCol_Header] = ImVec4(1.0f, 1.0f, 1.0f, 0.12f);
        style.Colors[ImGuiCol_ScrollbarBg] = ImVec4(0.0f, 0.0f, 0.0f, 0.0f);
#endif
    }


    void RFF2::renderImGui() {
#ifdef __ANDROID__
        renderMenuButtonImGui();
#endif
        renderControlImGui();
        renderStatusImGui();
    }

#ifdef __ANDROID__
    // [Android] Round three-dot button in the top-right corner, inside the system-bar insets (status bar, camera
    // cutout). Tapping it toggles the Control panel (showControl). The dots are drawn with the ImGui draw list, so no
    // icon font is needed.
    void RFF2::renderMenuButtonImGui() {
        const ImGuiIO &io = ImGui::GetIO();
        int it = 0, ib = 0, il = 0, ir = 0;
        glfwAndroidGetInsets(rootWindowContext->getWindow()->getWindow(), &it, &ib, &il, &ir);
        const float density = glfwAndroidGetDensityScale();
        const float size = 44.0f * density;
        const float margin = 8.0f * density;

        ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x - static_cast<float>(ir) - size - margin,
                                       static_cast<float>(it) + margin));
        ImGui::SetNextWindowSize(ImVec2(size, size));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, size * 0.5f);
        ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.0f, 0.0f, 0.0f, 0.55f));
        ImGui::Begin("##MenuButton", nullptr,
                     ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                             ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoNav |
                             ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoBringToFrontOnFocus);
        ImGui::SetCursorPos(ImVec2(0, 0));
        if (ImGui::InvisibleButton("##dots", ImVec2(size, size))) {
            showControl = !showControl;
        }
        const ImVec2 p = ImGui::GetWindowPos();
        ImDrawList *dl = ImGui::GetWindowDrawList();
        const float r = size * 0.075f;
        const float cx = p.x + size * 0.5f;
        const float cy = p.y + size * 0.5f;
        const ImU32 col = IM_COL32(255, 255, 255, 235);
        dl->AddCircleFilled(ImVec2(cx, cy - size * 0.2f), r, col);
        dl->AddCircleFilled(ImVec2(cx, cy), r, col);
        dl->AddCircleFilled(ImVec2(cx, cy + size * 0.2f), r, col);
        ImGui::End();
        ImGui::PopStyleColor();
        ImGui::PopStyleVar(2);
    }
#endif


    void RFF2::renderControlImGui() {
        if (!showControl)
            return;
#ifdef __ANDROID__
        // [Android] The Control panel is a fixed translucent panel below the menu button: full width in portrait,
        // at least 55% of the width in landscape, ending above the status bar. No title bar, not movable.
        {
            const ImGuiIO &io = ImGui::GetIO();
            int it = 0, ib = 0, il = 0, ir = 0;
            glfwAndroidGetInsets(rootWindowContext->getWindow()->getWindow(), &it, &ib, &il, &ir);
            const float density = glfwAndroidGetDensityScale();
            const float margin = 8.0f * density;
            const float top = static_cast<float>(it) + 44.0f * density + margin * 2;
            const float W = io.DisplaySize.x;
            const float H = io.DisplaySize.y;
            const bool portrait = H >= W;
            const float availW = W - static_cast<float>(il + ir) - margin * 2;
            const float panelW = portrait ? availW : std::min(availW, std::max(availW * 0.55f, 360.0f * density));
            const float bottom = H - static_cast<float>(ib) - margin - (showStatus ? statusBarHeight + margin : 0.0f);
            ImGui::SetNextWindowPos(ImVec2(W - static_cast<float>(ir) - margin - panelW, top));
            ImGui::SetNextWindowSize(ImVec2(panelW, std::max(100.0f, bottom - top)));
        }
        ImGui::Begin("Control", nullptr,
                     ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse |
                             ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoSavedSettings);
        // finger drag scrolling on non-interactive areas
        if (ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows) && !ImGui::IsAnyItemActive() &&
            ImGui::IsMouseDragging(ImGuiMouseButton_Left, 6.0f)) {
            ImGui::SetScrollY(ImGui::GetScrollY() - ImGui::GetIO().MouseDelta.y);
        }
        ImGui::Checkbox("Show Status", &showStatus);
#else
        ImGui::SetNextWindowSizeConstraints(ImVec2(300, 200), ImVec2(1920, 1080));
        ImGui::Begin("Control", nullptr);
#endif
        if (ImGui::BeginTabBar("Control")) {
            if (ImGuiUtils::BeginTabItem("File")) {
                FnFile::saveShader(*this);
                FnFile::saveMap(*this);
                FnFile::saveImage(*this);
                FnFile::saveLocation(*this);
                FnFile::loadShader(*this);
                FnFile::loadMap(*this);
                FnFile::loadLocation(*this);
                FnFile::autoSaveBackup(*this);
                ImGuiUtils::EndTabItem();
            }
            if (ImGuiUtils::BeginTabItem("Fractal")) {
                FnFractal::reference(*this);
                FnFractal::iterations(*this);
                FnFractal::mpa(*this);
                FnFractal::automaticIterations(*this);
                FnFractal::absoluteIterationMode(*this);
                FnFractal::hnre(*this);

                ImGuiUtils::EndTabItem();
            }
            if (ImGuiUtils::BeginTabItem("Render")) {
                FnRender::setResolutionProperties(*this);
                FnRender::setRenderProperties(*this);
                FnRender::setComputeShader(*this);
                ImGuiUtils::EndTabItem();
            }
            if (ImGuiUtils::BeginTabItem("Presets")) {
                FnPreset::calculation(*this);
                FnPreset::render(*this);
                FnPreset::resolution(*this);
                FnPreset::shader(*this);

                ImGuiUtils::EndTabItem();
            }
            if (ImGuiUtils::BeginTabItem("Shader")) {
                FnShader::palette(*this);
                FnShader::stripe(*this);
                FnShader::surface(*this);
                FnShader::color(*this);
                FnShader::fog(*this);
                FnShader::bloom(*this);
                FnShader::noiseReduction(*this);
#ifdef USE_EXPERIMENTAL_3D
                FnShader::fractal3D(*this);
#endif
                ImGuiUtils::EndTabItem();
            }
            if (ImGuiUtils::BeginTabItem("Video")) {
                FnVideo::dataSettings(*this);
                FnVideo::animationSettings(*this);
                FnVideo::exportSettings(*this);
                FnVideo::generateVidKeyframes(*this);
                FnVideo::exportZoomingVideo(*this);
                ImGuiUtils::EndTabItem();
            }
            if (ImGuiUtils::BeginTabItem("Explore")) {
                FnExplore::recompute(*this);
                FnExplore::regenerateApprox(*this);
                FnExplore::reset(*this);
                FnExplore::cancelRender(*this);
                FnExplore::moveCursorToCenter(*this);
                FnExplore::reuseReference(*this);
                FnExplore::moveToCenter(*this);
                FnExplore::goToOriginalReference(*this);
                FnExplore::locateCenteredReference(*this);
                FnExplore::locateMinibrot(*this);
                ImGuiUtils::EndTabItem();
            }
            ImGui::EndTabBar();
        }

        ImGui::End();
    }

#ifdef __ANDROID__
    // [Android] Status bar pinned to the bottom edge (toggle: "Show Status" in the Control panel). The items flow into as
    // many lines as the width needs. The number of lines is measured first, because the window has to be placed
    // at (bottom - height) before anything is drawn. The height is kept in statusBarHeight so the Control panel can
    // end above it.
    void RFF2::renderStatusImGui() {
        if (!showStatus) {
            statusBarHeight = 0;
            return;
        }
        const ImGuiIO &io = ImGui::GetIO();
        int it = 0, ib = 0, il = 0, ir = 0;
        glfwAndroidGetInsets(rootWindowContext->getWindow()->getWindow(), &it, &ib, &il, &ir);
        const float pad = 6.0f * glfwAndroidGetDensityScale();
        const float availW = io.DisplaySize.x - static_cast<float>(il + ir) - pad * 2;
        const float lineH = ImGui::GetTextLineHeight();
        const float sepW = ImGui::CalcTextSize("  |").x;

        // flow layout: measure first, so the bar height fits the number of lines
        int lines = 1;
        float x = 0;
        for (const auto &si: statusInfos) {
            if (si.status.empty()) continue;
            const float w = ImGui::CalcTextSize(si.status.c_str()).x + sepW;
            if (x > 0 && x + w > availW) {
                ++lines;
                x = 0;
            }
            x += w;
        }
        const float height = static_cast<float>(lines) * (lineH + 2.0f) + pad * 2;
        statusBarHeight = height;

        ImGui::SetNextWindowPos(ImVec2(static_cast<float>(il), io.DisplaySize.y - static_cast<float>(ib) - height));
        ImGui::SetNextWindowSize(ImVec2(io.DisplaySize.x - static_cast<float>(il + ir), height));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(pad, pad));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
        ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.0f, 0.0f, 0.0f, 0.62f));
        ImGui::Begin("##StatusBar", nullptr,
                     ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                             ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoNav |
                             ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoBringToFrontOnFocus);
        float cx = 0;
        bool first = true;
        for (const auto &si: statusInfos) {
            if (si.status.empty()) continue;
            const float w = ImGui::CalcTextSize(si.status.c_str()).x + sepW;
            if (!first && cx + w <= availW) {
                ImGui::SameLine(0, 0);
            } else if (!first) {
                cx = 0;
            }
            ImGui::TextUnformatted(si.status.c_str());
            ImGui::SameLine(0, 0);
            ImGui::TextDisabled("  |");
            cx += w;
            first = false;
        }
        ImGui::End();
        ImGui::PopStyleColor();
        ImGui::PopStyleVar(2);
    }
#else
    void RFF2::renderStatusImGui() {

        const float height = ImGui::GetTextLineHeight() + ImGui::GetStyle().WindowPadding.y * 2;

        ImGui::SetNextWindowPos(ImVec2(0, ImGui::GetIO().DisplaySize.y - height));
        ImGui::SetNextWindowSize(ImVec2(ImGui::GetIO().DisplaySize.x, height));

        ImGui::Begin("##StatusBar", nullptr,
                     ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                             ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);

        if (ImGui::IsWindowHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
            showControl = !showControl;
        }

        ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, ImVec2(0, 0));
        if (ImGui::BeginTable("StatusBarTable", static_cast<int>(statusInfos.size()), ImGuiTableFlags_BordersInner)) {
            for (auto &statusInfo: statusInfos) {
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(statusInfo.status.c_str());

                if (ImGui::IsItemHovered() && !statusInfo.tooltip.empty()) {
                    ImGui::BeginTooltip();
                    ImGui::TextUnformatted(statusInfo.tooltip.c_str());
                    ImGui::EndTooltip();
                }
            }
            ImGui::EndTable();
        }

        ImGui::PopStyleVar();
        ImGui::End();
    }
#endif

    void RFF2::refreshSharedImgContexts(const VkExtent2D extent) {
        using namespace SharedImageContextIndices;
        auto &sharedImg = rootWindowContext->getSharedImageContext();
        sharedImg.cleanupContexts();
        auto iiiGetter = [](const VkExtent2D ex, const VkFormat format, const VkImageUsageFlags usage) {
            return vkh::ImageInitInfo{
                    .imageType = VK_IMAGE_TYPE_2D,
                    .imageViewType = VK_IMAGE_VIEW_TYPE_2D,
                    .imageFormat = format,
                    .extent = {.width = ex.width, .height = ex.height, .depth = 1},
                    .useMipmap = VK_FALSE,
                    .arrayLayers = 1,
                    .samples = VK_SAMPLE_COUNT_1_BIT,
                    .imageTiling = VK_IMAGE_TILING_OPTIMAL,
                    .usage = usage,
                    .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
                    .properties = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
            };
        };

        // The main render images are color attachments that later passes sample with a linear filter. For
        // R16G16B16A16_UNORM, SAMPLED_IMAGE_FILTER_LINEAR is optional in Vulkan, and Mali-G78 does not support it
        // (the attachment usage itself is supported). Fall back to R16G16B16A16_SFLOAT, for which all three features
        // are mandatory. Unlike UNORM, SFLOAT does not clamp what is written to [0, 1], so values > 1 or NaN would
        // survive between passes (washed-out white image); android/compile-shaders.sh therefore clamps every
        // fragment shader output to [0, 1], which reproduces the UNORM behaviour.
        const VkFormat mainFormat = [this] {
            VkFormatProperties fp{};
            vkGetPhysicalDeviceFormatProperties(rootWindowContext->core.getPhysicalDeviceLoader().getPhysicalDeviceHandle(),
                                                VK_FORMAT_R16G16B16A16_UNORM, &fp);
            constexpr VkFormatFeatureFlags need = VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT | VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT |
                                                 VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT;
            const bool ok = (fp.optimalTilingFeatures & need) == need;
            vkh::logger::log("Main render image format: {}", ok ? "R16G16B16A16_UNORM" : "R16G16B16A16_SFLOAT (fallback)");
            return ok ? VK_FORMAT_R16G16B16A16_UNORM : VK_FORMAT_R16G16B16A16_SFLOAT;
        }();
        const auto internalImageExtent =
                RendererUtils::getInternalImageExtent(extent, settings.render.display.clarityMultiplier);
        const auto blurredImageExtent =
                RendererUtils::getBlurredImageExtent(extent, settings.render.display.clarityMultiplier);

        sharedImg.appendMultiframeImageContext(MF_MAIN_RENDER_IMAGE_PRIMARY,
                                               iiiGetter(internalImageExtent, mainFormat,
                                                         VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT |
                                                                 VK_IMAGE_USAGE_INPUT_ATTACHMENT_BIT |
                                                                 VK_IMAGE_USAGE_SAMPLED_BIT));
        sharedImg.appendMultiframeImageContext(
                MF_MAIN_RENDER_IMAGE_SECONDARY,
                iiiGetter(internalImageExtent, mainFormat,
                          VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_INPUT_ATTACHMENT_BIT |
                                  VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_SAMPLED_BIT));
        sharedImg.appendMultiframeImageContext(
                MF_MAIN_RENDER_IMAGE_DEPTH,
                iiiGetter(internalImageExtent, VK_FORMAT_D32_SFLOAT, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT));
        sharedImg.appendMultiframeImageContext(MF_MAIN_RENDER_DOWNSAMPLED_IMAGE_PRIMARY,
                                               iiiGetter(blurredImageExtent, VK_FORMAT_R8G8B8A8_UNORM,
                                                         VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT |
                                                                 VK_IMAGE_USAGE_SAMPLED_BIT |
                                                                 VK_IMAGE_USAGE_STORAGE_BIT));
        sharedImg.appendMultiframeImageContext(MF_MAIN_RENDER_DOWNSAMPLED_IMAGE_SECONDARY,
                                               iiiGetter(blurredImageExtent, VK_FORMAT_R8G8B8A8_UNORM,
                                                         VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT |
                                                                 VK_IMAGE_USAGE_SAMPLED_BIT |
                                                                 VK_IMAGE_USAGE_STORAGE_BIT));
    }

    void RFF2::overwriteMatrixFromMap(const RFFDynamicMapBinary &map) const {
        rootWindowContext->core.getLogicalDevice().waitDeviceIdle();
        const uint32_t iw = getIterationBufferWidth();
        const uint32_t ih = getIterationBufferHeight();
        if (iw != map.width || ih != map.height) {
            vkh::logger::log_err("Map size mismatch, {}x{} required but provided {}x{}", iw, ih, map.width, map.height);
            return;
        }

        renderer->descriptorStorage->iteration->setLogMaxIteration(map.logMaxIteration);
        renderer->descriptorStorage->iteration->applyLogMaxIteration();
        renderer->visibleIterationBufferData->fill(map.logIterations);
        renderer->updateStagingBuffer = true;
    }

    std::filesystem::path RFF2::getBackupPath(const char *ext) {
        return vkh::ExecutableUtils::getExecutableDirectory() /
               std::format("{}.{}", Constants::File::BACKUP_FILE_NAME, ext);
    }


    void RFF2::saveBackup() const {
        auto path = getBackupPath(Constants::File::EXT_LOCATION);
        saveCurrentLocation(path);
        path = getBackupPath(Constants::File::EXT_SHADER);
        saveCurrentShader(path);
    }

    void RFF2::saveCurrentLocation(const std::filesystem::path &path) const {
        const auto frt = settings.fractal; // clone the settings
        const auto &center = frt.reference.center;

        RFFBinary::exportFile(RFFLocationBinary(frt.general.logZoom, center.real.to_string(), center.imag.to_string(),
                                                frt.perturbation.logMaxIteration, frt.hnre.hnrePeriodRequests),
                              path);
    }


    void RFF2::saveCurrentShader(const std::filesystem::path &path) const {
        auto shd = settings.shader; // clone the settings
        RFFBinary::exportFile(RFFShaderBinary(std::move(shd)), path);
    }

    void RFF2::loadShader(const std::filesystem::path &path) {
        const auto shaderBinary = RFFBinary::importFile<RFFShaderBinary>(path);
        settings.shader = shaderBinary.shaderSettings;
        requests.requestShader();
    }


    void RFF2::loadLocation(const std::filesystem::path &path) {
        auto locationBinary = RFFBinary::importFile<RFFLocationBinary>(path);

        settings.fractal.reference.center = fixed_point_complex(
                locationBinary.real, locationBinary.imag,
                Perturbator::getExp10WithSettings(settings.fractal.reference, locationBinary.logZoom));
        settings.fractal.general.logZoom = locationBinary.logZoom;
        settings.fractal.perturbation.logMaxIteration = locationBinary.logMaxIteration;
        std::swap(settings.fractal.hnre.hnrePeriodRequests, locationBinary.hnrePeriodRequests);
        requests.requestRecompute();
    }

    int16_t RFF2::getMouseXOnIterationBuffer(const int mx) const {
        const float multiplier = settings.render.display.clarityMultiplier;
        return static_cast<int16_t>(static_cast<float>(mx) * multiplier);
    }

    int16_t RFF2::getMouseYOnIterationBuffer(const int my) const {
        const float multiplier = settings.render.display.clarityMultiplier;
        return static_cast<int16_t>(static_cast<float>(getIterationBufferHeight()) -
                                    static_cast<float>(my) * multiplier);
    }

    void RFF2::checkBackupLoad() {
        auto path = getBackupPath(Constants::File::EXT_LOCATION);
        if (std::filesystem::exists(path) &&
            vkh::logger::messagebox_yn("Info", "Last rendered data has been found. Do you want to load it?")) {
            if (!std::filesystem::exists(path))
                return; // user deleted file manually

            loadLocation(path);

            // also load shaders
            path = getBackupPath(Constants::File::EXT_SHADER);
            if (std::filesystem::exists(path))
                loadShader(path);
        }
    }

    void RFF2::recomputeThreaded(RecomputeMode recomputeMode) {

        state.createThread([this, recomputeMode] {
            Settings s = this->settings; // clone the settings
            const auto start = rootWindowContext->getWindow()->getTime();
            bool success = false;

            try {
                updateFractalFrame = false;
                matchSettingsBeforeCreatingRenderData(s);
                switch (recomputeMode) {
                    using enum RecomputeMode;
                    case ALL: {
                        const RFFResult r = prepareRenderData(start, s);
                        if (r == RFFResults::ERROR_NULL) {
                            this->settings.fractal.reference.reuse = false;
                            vkh::logger::log_err("Do not reuse Reference during reference calculation!");
                            requests.requestRecompute();
                            break;
                        }

                        success = r == RFFResults::SUCCESS;
                        break;
                    }
                    case APPROX: {
                        if (!renderData) {
                            vkh::logger::log_err("Do not request \"recreate Approximation\" for incomplete reference!");
                            break;
                        }

                        renderData->fractalSettings.mpa = s.fractal.mpa;
                        if (renderData->regenerateApprox(getFnCreatingTable(start)) != RFFResults::SUCCESS) {
                            vkh::logger::log_err("Do not request \"recreate Approximation\" for incomplete reference!");
                            success = false;
                        } else {
                            success = true;
                        }
                        break;
                    }
                    default:
                        throw vkh::exception_invalid_args("Unknown recompute mode");
                }
                loadSettingsFromRenderData(s);

                if (success) {
                    beforeIterationFill(s);
                    success = fillIteration(start, s);
                }
            } catch (allocation_cancelled &) {
                vkh::logger::log("Memory allocation cancelled by user");
            } catch (allocation_failed &) {
                vkh::logger::log("Memory allocation failed");
            }

            afterComputeFinally(success);
        });
    }

    void RFF2::moveCursorToCenter() const {
        if (!renderData || !renderData->getReference())
            return;

        auto offDex = static_cast<complex<dex>>(renderData->getReference()->hnreHighestData().mbNucleusOff);
        if (renderData->getPerturbator()) {
            offDex -= renderData->getPerturbator()->off;
        }

        const auto [width, height] = rootWindowContext->getSwapchain().getSwapchainExtent();

        // multiplying 1.01 to attract reference center to client center
        const std::array<int, 2> ib = iterationBufferConversion(
                settings.fractal.general.logZoom, settings.render.display.clarityMultiplier, offDex * dex(1.01));

        if (ib[0] >= 0 && ib[1] >= 0 && ib[0] < width && ib[1] < height) {
            moveCursor(ib[0], ib[1]);
        }
    }

    void RFF2::beforeIterationFill(const Settings &s) const {
        if (settings.explore.autoMoveCursorToCenter) {
            moveCursorToCenter();
        }

        renderer->descriptorStorage->iteration->setLogMaxIteration(s.fractal.perturbation.logMaxIteration);

        if (settings.file.autoSaveBackup)
            saveBackup();
    }

    void RFF2::matchSettingsBeforeCreatingRenderData(Settings &s) {
        if (s.render.computeShader.use) {
            s.fractal.reference.sync.referenceSynchronizationInterval = 1;
            s.fractal.reference.compression.minCompressSize = 0;
        }
    }

    void RFF2::loadSettingsFromRenderData(Settings &s) const { s.fractal = renderData->fractalSettings; }

    RFFResult RFF2::prepareRenderData(const double startTime, const Settings &s) {

        if (state.interruptRequested())
            return RFFResults::CANCELLED;

        const auto &frt = s.fractal;
        const double logZoom = frt.general.logZoom;

        setStatusMessage(Constants::Status::ZOOM_STATUS, std::format("Zoom : {}", Utilities::logToString(logZoom)));

        const dex dcMax = calcDcMax(logZoom, settings.render.display.clarityMultiplier);

        static size_t capacity = 0;
        if (renderData && renderData->getReference()) {
            capacity = renderData->getReference()->calcTotalLength();
        }


        if (state.interruptRequested())
            return RFFResults::CANCELLED;


        const int64_t exp10 = Perturbator::getExp10WithSettings(settings.fractal.reference, logZoom);
        if (frt.reference.reuse) {
            if (!renderData || !renderData->getReference()) {
                return RFFResults::ERROR_NULL;
            }
            if (const RFFResult r = renderData->translate(frt.general.logZoom, frt.perturbation, frt.reference.center);
                r != RFFResults::SUCCESS) {
                return r;
            }
        } else {
            renderData = nullptr;

            if (const RFFResult r = createAppropriateRenderData(s.render.computeShader.use && isComputeShaderAvailable(), logZoom, startTime, frt,
                                                                dcMax, exp10, capacity);
                r != RFFResults::SUCCESS) {
                return r;
            }
        }

        // sync settings

        const ReferenceDataBase &reference = *renderData->getReference();
        const size_t refLength = reference.calcTotalLength();
        const size_t mpaLen = approxTableCache ? approxTableCache->mpaTable.sizeUsed : 0;
        const dex period = reference.hnreMergedPeriod();

        setStatusMessage(Constants::Status::PERIOD_STATUS, periodToStatusString(period));

        setTooltipMessage(Constants::Status::PERIOD_STATUS,
                          std::format("Reference Size : {}\nMP-Approx Size : {}", Utilities::formatThousands(refLength),
                                      Utilities::formatThousands(mpaLen)));
        if (state.interruptRequested())
            return RFFResults::CANCELLED;

        return RFFResults::SUCCESS;
    }


    std::string RFF2::periodToStatusString(const dex period) {
        return std::format("Period : {}", Utilities::numToString(period));
    }

    void RFF2::loadSnapshot() const {

        const auto &srcCtx = renderer->descriptorStorage->iterationSnapshot->getResultIterationBuffer();
        const auto &dstCtx = renderer->visibleIterationBufferData->getContext();
        multithreadedManager->fence->waitAndReset();
        {
            const auto executor =
                    vkh::ScopedCommandBufferExecutor(*rootWindowContext, *multithreadedManager->commandBuffer,
                                                     *multithreadedManager->fence, nullptr, nullptr);
            vkh::BarrierUtils::cmdBufferMemoryBarrier(
                    multithreadedManager->commandBuffer->getCommandBufferHandle(), VK_ACCESS_SHADER_WRITE_BIT,
                    VK_ACCESS_TRANSFER_READ_BIT, srcCtx.buffer, 0, srcCtx.bufferSize,
                    VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
            vkh::BarrierUtils::cmdBufferMemoryBarrier(
                    multithreadedManager->commandBuffer->getCommandBufferHandle(),
                    VK_ACCESS_SHADER_WRITE_BIT | VK_ACCESS_SHADER_READ_BIT, VK_ACCESS_TRANSFER_WRITE_BIT, dstCtx.buffer,
                    0, dstCtx.bufferSize, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
            vkh::BufferImageContextUtils::cmdCopyBuffer(*multithreadedManager->commandBuffer, srcCtx, dstCtx);
            vkh::BarrierUtils::cmdBufferMemoryBarrier(
                    multithreadedManager->commandBuffer->getCommandBufferHandle(), VK_ACCESS_TRANSFER_WRITE_BIT,
                    VK_ACCESS_SHADER_READ_BIT, dstCtx.buffer, 0, dstCtx.bufferSize, VK_PIPELINE_STAGE_TRANSFER_BIT,
                    VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
        }

        multithreadedManager->fence->wait();
        renderer->visibleIterationBufferData->loadIfDefault();
    }


    bool RFF2::fillIteration(const double startTime, const Settings &s) {

        if (state.interruptRequested())
            return false;

        const auto floatDat = dynamic_cast<FloatMB2RenderData *>(renderData.get());
        const auto fexDat = dynamic_cast<FexMB2RenderData *>(renderData.get());
        const auto doubleDat = dynamic_cast<DoubleMB2RenderData *>(renderData.get());
        const auto dexDat = dynamic_cast<DexMB2RenderData *>(renderData.get());
        // CPU iteration whenever the GPU can not run the compute iterators (no Float64/Int64)
        if (s.render.computeShader.use && isComputeShaderAvailable() && renderData->getReference()) {
            if (renderData->getReference()->hnreCount() > 1) {
                Utilities::updateNotice("\"Compute shader\" feature in HNRE reference");
                return false;
            }


            renderer->rg0->iterationPalette->setPerturbationMainIterator(PerturbationMainIterator::GPU);
            if (floatDat) {
                fillIterationComputeShader<float, fex>(startTime, s);
            } else if (fexDat) {
                fillIterationComputeShader<fex, float>(startTime, s);
            } else {
                vkh::logger::log_err(
                        "Invalid perturbation state! please turn off reuse reference and press 'recompute'");
            }
        } else {
            renderer->rg0->iterationPalette->setPerturbationMainIterator(PerturbationMainIterator::CPU);
            if (isComputeShaderAvailable()) {
                renderer->computeIterateFex->clearMeta(*computeShaderManager->commandPool);
                renderer->computeIterateFloat->clearMeta(*computeShaderManager->commandPool);
            }
            if (doubleDat) {
                fillIterationMultithreaded(*doubleDat->perturbator, startTime, s);
            } else if (dexDat) {
                fillIterationMultithreaded(*dexDat->perturbator, startTime, s);
            } else {
                vkh::logger::log_err(
                        "Invalid perturbation state! please turn off reuse reference and press 'recompute'");
            }
        }

        if (state.interruptRequested()) {
            return false;
        }

        const auto [min, max] = std::ranges::minmax(renderer->visibleIterationBufferData->getData());
        setTooltipMessage(Constants::Status::ITERATION_STATUS,
                          std::format("Min : {}\nMax : {}", Utilities::numToString(rff_math::exp10(min)),
                                      Utilities::numToString(rff_math::exp10(max))));

        setStatusMessage(Constants::Status::RENDER_STATUS, "Done");
        return true;
    }

    void RFF2::afterComputeFinally(const bool success) {
        if (!success) {
            // vkh::logger::log("Recompute cancelled.");
        }
        auto expected = ComputeState::RUNNING;
        requests.recomputeRequestedState.compare_exchange_strong(expected, success ? ComputeState::IDLE
                                                                                   : ComputeState::CANCELLED);
        backgroundThreads.notifyAll();
    }
} // namespace merutilm::rff2
