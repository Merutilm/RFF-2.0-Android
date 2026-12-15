//
// Created by Merutilm on 2025-09-09.
// Modified by Claude Opus 5.5 on 2026-12-15.
//   Android port: MiniCV instead of OpenCV.
//

#pragma once
#include "../util/MiniCV.hpp"
#include "vulkan-helper/engine/configurator/GeneralPostProcessGraphicsPipelineConfigurator.hpp"

namespace merutilm::rff2 {
    struct GPCStaticImage2Map final : public vkh::GeneralPostProcessGraphicsPipelineConfigurator {
        static constexpr uint32_t SET_IMAGES = 0;
        static constexpr uint32_t BINDING_IMAGES_NORMAL = 0;
        static constexpr uint32_t BINDING_IMAGES_ZOOMED = 1;

        static constexpr uint32_t SET_VIDEO = 1;

        explicit GPCStaticImage2Map(vkh::Engine &engine, vkh::WindowContext &wc) :
            GeneralPostProcessGraphicsPipelineConfigurator(engine, wc,
                                                           "vk_static_2_image.frag") {}

        ~GPCStaticImage2Map() override = default;

        GPCStaticImage2Map(const GPCStaticImage2Map &) = delete;

        GPCStaticImage2Map &operator=(const GPCStaticImage2Map &) = delete;

        GPCStaticImage2Map(GPCStaticImage2Map &&) = delete;

        GPCStaticImage2Map &operator=(GPCStaticImage2Map &&) = delete;

        void updateQueue(vkh::DescriptorUpdateQueue &queue, uint32_t frameIndex) override;

        void pipelineInitialized() override;

        void renderContextRefreshed() override;

        void setImages(const cv::Mat &normal, const cv::Mat &zoomed) const;

    protected:
        void configurePushConstant(vkh::PipelineLayoutManager &pipelineLayoutManager) override;

        void configureDescriptors(std::vector<vkh::Descriptor *> &descriptors) override;
    };
} // namespace merutilm::rff2
