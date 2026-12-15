//
// Created by Merutilm on 2025-09-06.
// Modified by Claude Opus 5.5 on 2026-12-15.
//   Android port: H.264 export through MediaCodec (AndroidVideoEncoder), caption drawn with a built-in bitmap font.
//
#include "VideoWindow.hpp"

#include "../io/RFFDynamicMapBinary.hpp"
#include "../io/RFFStaticMapBinary.hpp"
#include "../util/Utilities.h"
#include "IOUtilities.h"
#include "../util/MiniCV.hpp"
#ifdef __ANDROID__
#include <thread>
#include "AndroidVideoEncoder.hpp"
#endif

namespace merutilm::rff2 {
    VideoWindow::VideoWindow(RFF2 &app, const int width, const int height) :
        app(app), width(width), height(height) {
        VideoWindow::init();
    }

    VideoWindow::~VideoWindow() { VideoWindow::cleanup(); }

    void VideoWindow::createVideo(RFF2 &app, const std::filesystem::path &open,
                                  const std::filesystem::path &save, const Settings &settingsClone) {
        uint32_t imgWidth = 0;
        uint32_t imgHeight = 0;

        const bool isWindow = app.rootWindowContext->getWindow()->getWindow();


        if (!isWindow) {
            vkh::logger::log_err("Main window doesn't exist");
            return;
        }

        if (app.engine->isValidWindowContext(Constants::VulkanWindow::VIDEO_WINDOW_ATTACHMENT_INDEX)) {
            vkh::logger::log_err("Video processor already using");
            return;
        }


        if (settingsClone.video.data.isStatic) {
            const RFFStaticMapBinary targetMap = RFFStaticMapBinary::readByID(open, 1);
            if (!targetMap.hasData()) {
                vkh::logger::log_err("Cannot create video. There is no samples in the directory");
                return;
            }

            imgWidth = targetMap.width;
            imgHeight = targetMap.height;
        } else {
            const RFFDynamicMapBinary targetMap = RFFDynamicMapBinary::readByID(open, 1);
            if (!targetMap.hasData()) {
                vkh::logger::log_err("Cannot create video. There is no samples in the directory");
                return;
            }

            imgWidth = targetMap.width;
            imgHeight = targetMap.height;
        }


        const auto cw = static_cast<uint32_t>(std::min(imgWidth, 1280u));
        const auto ch = cw * imgHeight / imgWidth;
        auto window = VideoWindow(app, static_cast<int>(cw), static_cast<int>(ch));
        window.initScene(VkExtent2D{imgWidth, imgHeight}, settingsClone);
        auto &manager = *window.scene;
        GLFWwindow *handle = manager.getWindowContext().getWindow()->getWindow();

        const auto &[defaultZoomIncrement, isStatic] = settingsClone.video.data;
        const auto &[overZoom, showText, mps] = settingsClone.video.animation;
        const auto &[fps, bitrate] = settingsClone.video.exportation;


#ifdef __ANDROID__
        // [Android] Encode into "<name>.part" and rename it when finished. The save path is a temp file that
        // RffActivity copies to the chosen document once it stops changing; with the side file it only appears
        // when the video is complete, so a slow frame can not get a half-written video exported.
        const std::filesystem::path partPath = save.string() + ".part";
        AndroidVideoEncoder writer;
        // bitrate setting is in kbps
        if (!writer.open(partPath.string(), static_cast<int>(imgWidth), static_cast<int>(imgHeight), fps,
                         static_cast<int>(bitrate) * 1000)) {
            vkh::logger::log_err("Cannot open file!!");
            return;
        }
#else
        cv::VideoWriter writer;
        writer.open(save.string(), cv::CAP_FFMPEG, cv::VideoWriter::fourcc('a', 'v', 'c', '1'), fps,
                    cv::Size(static_cast<int>(imgWidth), static_cast<int>(imgHeight)));

        if (!writer.isOpened()) {
            vkh::logger::log_err("Cannot open file!!");
            return;
        }
#endif

        auto &[mutex, ratio, remainedTimeStr] = app.getVideoProgressInfo();
        const auto frameInterval = mps / fps;
        uint32_t maxNumber;
        if (isStatic) {
            IOUtilities::generateFilename(open, Constants::File::EXT_STATIC_MAP, &maxNumber);
        } else {
            IOUtilities::generateFilename(open, Constants::File::EXT_DYNAMIC_MAP, &maxNumber);
        }
        --maxNumber;

        const double minNumber = -overZoom;
        double currentFrame = maxNumber;
        double currentSec = 0;
        uint32_t pf1 = UINT32_MAX;
        const double startSec = std::chrono::duration_cast<std::chrono::duration<double>>(
                                       std::chrono::high_resolution_clock::now().time_since_epoch())
                                       .count();

        RFFDynamicMapBinary zoomedDynamic = RFFDynamicMapBinary::DEFAULT;
        RFFDynamicMapBinary normalDynamic = RFFDynamicMapBinary::DEFAULT;
        RFFStaticMapBinary zoomedStatic = RFFStaticMapBinary::DEFAULT;
        RFFStaticMapBinary normalStatic = RFFStaticMapBinary::DEFAULT;
        cv::Mat zoomedStaticImage = cv::Mat::zeros(static_cast<int>(imgHeight), static_cast<int>(imgWidth), CV_16UC4);
        cv::Mat normalStaticImage = cv::Mat::zeros(static_cast<int>(imgHeight), static_cast<int>(imgWidth), CV_16UC4);

        manager.setStatic(isStatic);

        while (currentFrame > minNumber && !glfwWindowShouldClose(handle)) {

            currentFrame -= frameInterval;
            currentSec += 1.0f / fps;
            bool requiredRefresh = false;


            if (currentFrame < 1) {
                if (0 != pf1) {
                    if (isStatic) {
                        zoomedStatic = RFFStaticMapBinary::DEFAULT;
                        normalStatic = RFFStaticMapBinary::readByID(open, 1);
                        zoomedStaticImage = cv::Mat::zeros(static_cast<int>(imgHeight), static_cast<int>(imgWidth), CV_16UC4);
                        normalStaticImage = RFFStaticMapBinary::loadImageByID(open, 1);
                    } else {
                        zoomedDynamic = RFFDynamicMapBinary::DEFAULT;
                        normalDynamic = RFFDynamicMapBinary::readByID(open, 1);
                    }
                    pf1 = 0;
                    requiredRefresh = true;
                }
            } else {
                if (const auto f1 = static_cast<uint32_t>(currentFrame); f1 != pf1) {
                    const uint32_t f2 = f1 + 1;
                    if (isStatic) {
                        zoomedStatic = RFFStaticMapBinary::readByID(open, f1);
                        normalStatic = RFFStaticMapBinary::readByID(open, f2);
                        zoomedStaticImage = RFFStaticMapBinary::loadImageByID(open, f1);
                        normalStaticImage = RFFStaticMapBinary::loadImageByID(open, f2);
                    } else {
                        zoomedDynamic = RFFDynamicMapBinary::readByID(open, f1);
                        normalDynamic = RFFDynamicMapBinary::readByID(open, f2);
                    }
                    pf1 = f1;
                    requiredRefresh = true;
                }
            }

            manager.setCurrentFrame(currentFrame);
            if (requiredRefresh) {
                if (isStatic) {
                    manager.setMap(&normalStatic, &zoomedStatic);
                    manager.applyCurrentStaticImage(normalStaticImage, zoomedStaticImage);
                } else {
                    manager.setMap(&normalDynamic, &zoomedDynamic);
                    manager.applyCurrentDynamicMap(normalDynamic, zoomedDynamic, currentFrame);
                    manager.setMaxIterationDynamic(currentFrame < 1 ? normalDynamic.logMaxIteration : std::min(normalDynamic.logMaxIteration, zoomedDynamic.logMaxIteration));
                }
            }

            std::condition_variable cv;
            while (!manager.getWindowContext().getWindow()->canRenderNow()) {
                // noop, TODO - busy waiting anti pattern, use wait and notify via conditional variable
#ifdef __ANDROID__
                std::this_thread::yield(); // _mm_pause is x86 only
#else
                _mm_pause();
#endif
            }
            manager.setTime(currentSec);
            manager.renderOnce();
            VideoBufferCache buffer = manager.createImage();
#ifdef __ANDROID__
            const cv::Mat frame = generateFrame(buffer, static_cast<int>(imgWidth), showText);
            writer.write(frame.data, frame.cols); // 8-bit BGR rows of frame.cols pixels
#else
            writer << generateFrame(buffer, static_cast<int>(imgWidth), showText);
#endif

            const double progressRatio =
                    (static_cast<double>(maxNumber) - currentFrame) / (static_cast<double>(maxNumber) + overZoom);
            const double spentSec = std::chrono::duration_cast<std::chrono::duration<double>>(
                                           std::chrono::high_resolution_clock::now().time_since_epoch())
                                           .count() -
                                   startSec;
            const auto remainedSec = static_cast<uint64_t>((1 - progressRatio) / progressRatio * spentSec);

            std::scoped_lock lock(mutex);
            ratio = progressRatio;
            remainedTimeStr = std::format("Processing... {:.2f}% [{}]", std::clamp(progressRatio, 0.0, 1.0) * 100,
                                              Utilities::formatTime(remainedSec));
        }

#ifdef __ANDROID__
        writer.close();
        std::error_code renameError;
        std::filesystem::rename(partPath, save, renameError);
        if (renameError) vkh::logger::log_err("Cannot save the video file: {}", renameError.message());
#else
        writer.release();
#endif

        app.engine->getCore().getLogicalDevice().waitDeviceIdle();
        vkh::logger::log("Render Finished!");

        std::scoped_lock lock(mutex);
        ratio = 0;
    }


#ifdef __ANDROID__
    namespace {
        // [Android] 5x7 bitmap glyphs for the zoom caption (cv::putText is not available without OpenCV).
        // Each string is 7 rows x 5 columns, row-major, '1' = pixel set. Only the characters that
        // "Zoom : 1.234E567" needs are defined; anything else draws a box.
        const char *glyph5x7(const char c) {
            switch (c) {
                case '0': return "01110100011001110101110011000101110";
                case '1': return "00100011000010000100001000010001110";
                case '2': return "01110100010000100010001000100011111";
                case '3': return "11111000100010000010000011000101110";
                case '4': return "00010001100101010010111110001000010";
                case '5': return "11111100001111000001000011000101110";
                case '6': return "00110010001000011110100011000101110";
                case '7': return "11111000010001000100010000100001000";
                case '8': return "01110100011000101110100011000101110";
                case '9': return "01110100011000101111000010001001100";
                case 'Z': return "11111000010001000100010001000011111";
                case 'o': return "00000000000111010001100011000101110";
                case 'm': return "00000000001101010101101011000110001";
                case ':': return "00000011000110000000011000110000000";
                case '.': return "00000000000000000000000000110001100";
                case 'e': return "00000000000111010001111111000001110";
                case 'E': return "11111100001000011110100001000011111";
                case '+': return "00000001000010011111001000010000000";
                case '-': return "00000000000000011111000000000000000";
                case ' ': return "00000000000000000000000000000000000";
                default: return "11111100011000110001100011000111111";
            }
        }

        // Draws text into an 8-bit BGR image. Every glyph pixel becomes a scale x scale block, the advance is
        // 6 * scale (5 columns + 1 column gap), `baseline` is the bottom of the glyph cell, `value` the gray level.
        void drawText(const cv::Mat &img, const std::string &text, const int x0, const int baseline, const int scale,
                      const uint8_t value) {
            const int top = baseline - 7 * scale;
            for (size_t i = 0; i < text.size(); ++i) {
                const char *g = glyph5x7(text[i]);
                const int gx = x0 + static_cast<int>(i) * 6 * scale;
                for (int gy = 0; gy < 7; ++gy) {
                    for (int gc = 0; gc < 5; ++gc) {
                        if (g[gy * 5 + gc] != '1') continue;
                        for (int sy = 0; sy < scale; ++sy) {
                            const int y = top + gy * scale + sy;
                            if (y < 0 || y >= img.rows) continue;
                            for (int sx = 0; sx < scale; ++sx) {
                                const int x = gx + gc * scale + sx;
                                if (x < 0 || x >= img.cols) continue;
                                uint8_t *p = img.data + (static_cast<size_t>(y) * img.cols + x) * 3;
                                p[0] = p[1] = p[2] = value;
                            }
                        }
                    }
                }
            }
        }
    } // namespace
#endif

    cv::Mat VideoWindow::generateFrame(const VideoBufferCache &buffer, const int imgWidth, const bool showText) {

        auto &img = buffer.image;
#ifdef __ANDROID__
        // same placement as the desktop version: a black copy offset by ~scale/2 as a shadow, then the white text
        if (showText) {
            const int xg = std::max(1, imgWidth / 72);
            const int yg = std::max(1, imgWidth / 192);
            const int loc = std::max(1, imgWidth / 40);
            const int scale = std::max(1, imgWidth / 480);
            const int off = std::max(1, scale / 2);
            const std::string zoomStr = std::format("Zoom : {}", Utilities::logToString(buffer.logZoom));
            drawText(img, zoomStr, xg + off, loc + yg + off, scale, 0);
            drawText(img, zoomStr, xg, loc + yg, scale, 255);
        }
#else
        if (showText) {
            const int xg = std::max(1, imgWidth / 72);
            const int yg = std::max(1, imgWidth / 192);
            const int loc = std::max(1, imgWidth / 40);
            const float size = std::max(1.0f, static_cast<float>(imgWidth) / 800);
            const int off = std::max(1, loc / 15);
            const int tkn = std::max(1, off / 2);

            const std::string zoomStr = std::format("Zoom : {}", Utilities::logToString(buffer.logZoom));
            cv::putText(img, zoomStr, cv::Point(xg + off, loc + yg + off), cv::FONT_HERSHEY_PLAIN, size,
                        cv::Scalar(0, 0, 0));
            cv::putText(img, zoomStr, cv::Point(xg, loc + yg), cv::FONT_HERSHEY_PLAIN, size, cv::Scalar(255, 255, 255),
                        tkn, cv::LINE_AA);
        }
#endif
        return img;
    }


    void VideoWindow::initScene(const VkExtent2D &videoExtent, const Settings &targetSettings) {

        vkh::WindowInitializerSettings wic{
                .framerate = 60,
                .name = "Video Window",
                .icon = "../res/icon.png",
                .widthInfo = {.min = 0, .max = GLFW_DONT_CARE, .first = width},
                .heightInfo = {.min = 0, .max = GLFW_DONT_CARE, .first = height},
                .resizable = false,
                .filedrop = false,
        };

        auto &videoWc =
                app.engine->attachWindowContext(std::move(wic), Constants::VulkanWindow::VIDEO_WINDOW_ATTACHMENT_INDEX);

        scene = std::make_unique<VideoWindowRenderManager>(*app.engine, videoWc, videoExtent, targetSettings);
    }

    void VideoWindow::init() {}


    void VideoWindow::cleanup() {
        app.engine->getCore().getLogicalDevice().waitDeviceIdle();
        scene = nullptr;
        app.engine->detachWindowContext(Constants::VulkanWindow::VIDEO_WINDOW_ATTACHMENT_INDEX);
    }
} // namespace merutilm::rff2
