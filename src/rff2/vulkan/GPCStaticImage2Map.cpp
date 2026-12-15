//
// Created by Merutilm on 2025-09-09.
// Modified by Claude Opus 5.5 on 2026-12-15.
//   Android port: 8-bit fallback for GPUs without linear filtering of R16G16B16A16_UNORM.
//

#include <vector>
#include "GPCStaticImage2Map.hpp"

#include "../io/RFFStaticMapBinary.hpp"
#include "desc/SharedDescriptorTemplate.hpp"
#include "vulkan-helper/engine/repo/GlobalSamplerRepo.hpp"
#include "vulkan-helper/util/BufferImageContextUtils.hpp"

namespace merutilm::rff2 {
    void GPCStaticImage2Map::updateQueue(vkh::DescriptorUpdateQueue &queue, uint32_t frameIndex) {
        //noop
    }

    void GPCStaticImage2Map::pipelineInitialized() {
        //noop
    }

    void GPCStaticImage2Map::renderContextRefreshed() {
        //noop
    }

    void GPCStaticImage2Map::setImages(const cv::Mat &normal, const cv::Mat &zoomed) const {
        // These images are sampled with a linear filter. Linear filtering of R16G16B16A16_UNORM is optional
        // (not supported on Mali); fall back to 8-bit RGBA there.
        VkFormatProperties fp{};
        vkGetPhysicalDeviceFormatProperties(wc.core.getPhysicalDeviceLoader().getPhysicalDeviceHandle(),
                                            VK_FORMAT_R16G16B16A16_UNORM, &fp);
        const bool linear16 = (fp.optimalTilingFeatures & VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT) != 0;
        const auto upload = [&](const cv::Mat &m) {
            const auto w = static_cast<uint32_t>(m.cols);
            const auto h = static_cast<uint32_t>(m.rows);
            if (linear16) {
                return vkh::BufferImageContextUtils::imageFromByteColorArray(wc.core, wc.getCommandPool(), VK_FORMAT_R16G16B16A16_UNORM,
                                                                             w, h, 4, 16, false, reinterpret_cast<std::byte *>(m.data));
            }
            std::vector<uint8_t> px(static_cast<size_t>(w) * h * 4);
            const auto *src = reinterpret_cast<const uint16_t *>(m.data);
            // 16 -> 8 bit: keep the high byte; (v >> 8) / 255 matches v / 65535 to within one 8-bit step
            for (size_t i = 0; i < px.size(); ++i) px[i] = static_cast<uint8_t>(src[i] >> 8);
            return vkh::BufferImageContextUtils::imageFromByteColorArray(wc.core, wc.getCommandPool(), VK_FORMAT_R8G8B8A8_UNORM,
                                                                         w, h, 4, 8, false, reinterpret_cast<std::byte *>(px.data()));
        };
        const auto n = upload(normal);
        const auto z = upload(zoomed);
        auto &imageDesc = getDescriptor(SET_IMAGES);
        imageDesc.get<vkh::CombinedImageSampler>(0, BINDING_IMAGES_NORMAL).setUniqueImageContext(n);
        imageDesc.get<vkh::CombinedImageSampler>(0, BINDING_IMAGES_ZOOMED).setUniqueImageContext(z);
        writeDescriptorMF([&imageDesc](vkh::DescriptorUpdateQueue &queue, const uint32_t frameIndex) {
            imageDesc.queue(queue, frameIndex, {}, {BINDING_IMAGES_NORMAL, BINDING_IMAGES_ZOOMED});
        });
    }

    void GPCStaticImage2Map::configurePushConstant(vkh::PipelineLayoutManager &pipelineLayoutManager) {
        //noop
    }

    void GPCStaticImage2Map::configureDescriptors(std::vector<vkh::Descriptor *> &descriptors) {
        vkh::Sampler &sampler = pickFromGlobalRepository<vkh::GlobalSamplerRepo, vkh::Sampler &>(
            VkSamplerCreateInfo{
                .sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO,
                .pNext = nullptr,
                .flags = 0,
                .magFilter = VK_FILTER_LINEAR,
                .minFilter = VK_FILTER_LINEAR,
                .mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR,
                .addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
                .addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
                .addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
                .mipLodBias = 0,
                .anisotropyEnable = VK_FALSE,
                .maxAnisotropy = 0,
                .compareEnable = VK_FALSE,
                .compareOp = VK_COMPARE_OP_ALWAYS,
                .minLod = 0,
                .maxLod = 0,
                .borderColor = VK_BORDER_COLOR_FLOAT_OPAQUE_BLACK,
                .unnormalizedCoordinates = VK_FALSE,
            });
        auto descManager = vkh::DescriptorManager();

        descManager.appendCombinedImgSampler(BINDING_IMAGES_NORMAL,
                                              VK_SHADER_STAGE_FRAGMENT_BIT,
                                              std::make_unique<vkh::CombinedImageSampler>(
                                                  wc.core, sampler, false));
        descManager.appendCombinedImgSampler(BINDING_IMAGES_ZOOMED,
                                              VK_SHADER_STAGE_FRAGMENT_BIT,
                                              std::make_unique<vkh::CombinedImageSampler>(
                                                  wc.core, sampler, false));
        appendUniqueDescriptor(SET_IMAGES, descriptors, std::move(descManager));
        appendDescriptor<SharedDescriptorTemplate::DescVideo>(SET_VIDEO, descriptors);
    }
}
