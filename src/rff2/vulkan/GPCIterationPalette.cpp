//
// Created by Merutilm on 2025-07-29.
// Modified by Claude Opus 5.5 on 2026-12-15.
//   Android port: descriptor sets 0..2 only for the RFF_FP32 shader variant.
//

#include "../vulkan/GPCIterationPalette.hpp"

#include "../settings/PerturbationMainIterator.hpp"
#include "../settings/ShdPaletteSettings.h"
#include "../util/Utilities.h"
#include "GPCSmoothZoom.hpp"
#include "desc/SharedDescriptorTemplate.hpp"
#include "vulkan-helper/util/BufferImageContextUtils.hpp"
#include "vulkan-helper/util/DescriptorUpdater.hpp"
#include "vulkan-helper/engine/pipeline/ShaderModule.hpp"

namespace merutilm::rff2 {
    vkh::PipelineSpecialization GPCIterationPalette::createSpecializationInfo() {
        auto values = Selectable::values<PerturbationMainIterator>();
        vkh::PipelineSpecialization specialization(values.size());
        specialization.appendEntry(SPECIALIZATION_PERTURBATION_MAIN_ITERATOR, std::move(values));
        return specialization;
    }


    void GPCIterationPalette::updateQueue(vkh::DescriptorUpdateQueue &queue, const uint32_t frameIndex) {
        //noop
    }
    void GPCIterationPalette::setPerturbationMainIterator(PerturbationMainIterator mainIterator) {
        specializationIndex = static_cast<uint32_t>(mainIterator);
    }




    void GPCIterationPalette::pipelineInitialized() {
        using namespace SharedDescriptorTemplate;
        auto &timeDesc = getDescriptor(SET_TIME);
        auto &iterDesc = getDescriptor(SET_ITERATION);
        writeDescriptorMF([&timeDesc, &iterDesc](vkh::DescriptorUpdateQueue &queue, const uint32_t frameIndex) {
            timeDesc.queue(queue, frameIndex, {}, {DescTime::BINDING_UBO_TIME});
            iterDesc.queue(queue, frameIndex, {}, {DescIteration::BINDING_UBO_ITERATION_INFO});
        });
    }

    void GPCIterationPalette::renderContextRefreshed() {
        // no operation
    }


    void GPCIterationPalette::configurePushConstant(vkh::PipelineLayoutManager &pipelineLayoutManager) {
        // noop
    }

    void GPCIterationPalette::configureDescriptors(std::vector<vkh::Descriptor *> &descriptors) {
        using namespace SharedDescriptorTemplate;
        appendDescriptor<DescIteration>(SET_ITERATION, descriptors);
        appendDescriptor<DescPalette>(SET_PALETTE, descriptors);
        appendDescriptor<DescTime>(SET_TIME, descriptors);
        // The RFF_FP32 variant of vk_iteration_palette.frag declares only sets 0..2: batch result / smooth zoom /
        // snapshot serve the GPU iterator, which needs Float64 + Int64 and never runs on such GPUs. The pipeline
        // layout has to match the shader, so the other sets are not appended.
        if (!engine.getCore().getPhysicalDeviceLoader().getPhysicalDeviceFeatures().shaderFloat64 ||
            vkh::ShaderModule::forceFp32)
            return;
        appendDescriptor<DescBatchResult>(SET_BATCH_RESULT, descriptors);
        appendDescriptor<DescSmoothZoom>(SET_SMOOTH_ZOOM, descriptors);
        appendDescriptor<DescIterationSnapshotVariant>(SET_SNAPSHOT, descriptors);
    }
} // namespace merutilm::rff2
