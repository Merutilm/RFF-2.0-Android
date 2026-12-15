//
// Created by Merutilm on 2025-07-13.
// Modified by Claude Opus 5.5 on 2026-12-15.
//   Android port: shaders are loaded from the extracted assets; float32 variants on GPUs without shaderFloat64.
//

#include <vulkan-helper/engine/pipeline/ShaderModule.hpp>

#include <algorithm>

#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vulkan-helper/base/vkh_base.hpp>

#include "vulkan-helper/util/ExecutableUtils.hpp"


namespace merutilm::vkh {

    ShaderModule::ShaderModule(Core &core, const std::string &filename) :
        CoreHandler(core), shaderStage(findShaderStageForName(filename)), filename(SHADER_PATH_PREFIX + filename + ".spv") {
        ShaderModule::init();
    }

    ShaderModule::~ShaderModule() { ShaderModule::cleanup(); }

    VkShaderStageFlagBits ShaderModule::findShaderStageForName(const std::string &filename) {
        std::string filenameLower = filename;
        std::ranges::transform(filename, filenameLower.begin(), tolower);

        if (filenameLower.ends_with(".vert"))
            return VK_SHADER_STAGE_VERTEX_BIT;
        if (filenameLower.ends_with(".frag"))
            return VK_SHADER_STAGE_FRAGMENT_BIT;
        if (filenameLower.ends_with(".geom"))
            return VK_SHADER_STAGE_GEOMETRY_BIT;
        if (filenameLower.ends_with(".comp"))
            return VK_SHADER_STAGE_COMPUTE_BIT;
        throw exception_invalid_args("unsupported extension : " +
                                     filenameLower.substr(filenameLower.find_last_of('.') + 1));
    }



    void ShaderModule::init() {

        std::filesystem::path filePath = ExecutableUtils::getExecutableDirectory() / ".." / filename;
        if (!rootOverride.empty()) {
            // [Android] rootOverride = extracted asset directory. Every shader exists twice:
            //   shaders/out/      : original source, uses double (needs shaderFloat64)
            //   shaders/out_fp32/ : same source compiled with -DRFF_FP32, double -> float (any GPU, e.g. Mali-G78)
            // See android/compile-shaders.sh and shaders/include/real.glsl. Shaders that only make sense with
            // float64 (compute iterators) have no fp32 variant; they are never created on such GPUs.
            const bool fp64 = core.getPhysicalDeviceLoader().getPhysicalDeviceFeatures().shaderFloat64 && !forceFp32;
            std::string name = filename;
            if (!fp64) {
                if (const auto pos = name.find("shaders/out/"); pos != std::string::npos)
                    name.replace(pos, 12, "shaders/out_fp32/");
            }
            filePath = std::filesystem::path(rootOverride) / name;
        }
        std::ifstream file(filePath, std::ios::binary);
        if (!file.is_open()) {
            throw exception_invalid_args("invalid filename : " + filename);
        }
        auto codeStr = std::vector(std::istreambuf_iterator(file), {});
        const VkShaderModuleCreateInfo info = {
                .sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO,
                .pNext = nullptr,
                .flags = 0,
                .codeSize = codeStr.size(),
                .pCode = reinterpret_cast<uint32_t *>(codeStr.data()),
        };
        if (vkCreateShaderModule(core.getLogicalDevice().getLogicalDeviceHandle(), &info, nullptr, &shaderModule) !=
            VK_SUCCESS) {
            throw exception_init("Failed to create shader module!");
        }
    }

    void ShaderModule::cleanup() {
        vkDestroyShaderModule(core.getLogicalDevice().getLogicalDeviceHandle(), shaderModule, nullptr);
    }
} // namespace merutilm::vkh
