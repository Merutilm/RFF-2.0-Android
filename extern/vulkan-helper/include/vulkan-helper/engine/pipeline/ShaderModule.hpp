//
// Created by Merutilm on 2025-07-13.
// Modified by Claude Opus 5.5 on 2026-12-15.
//   Android port: shader root override (extracted assets) and the float32 shader variant switch.
//

#pragma once
#include <string>
#include <vulkan-helper/handle/CoreHandler.hpp>

namespace merutilm::vkh {
    class ShaderModule final : public CoreHandler {

        static constexpr auto SHADER_PATH_PREFIX = "shaders/out/";

    public:
        // [Android] Directory that contains shaders/out and shaders/out_fp32. The APK assets are extracted to the
        // app's private data directory at startup (android_main in Main.cpp), so the shaders are loaded from
        // <rootOverride>/shaders/out*/... instead of <executable dir>/../shaders/out/...
        // Empty on desktop: the original lookup is used unchanged.
        inline static std::string rootOverride = {};
        // Debug switch: load the float32 variants (shaders/out_fp32, compiled with -DRFF_FP32) even on a GPU that
        // supports shaderFloat64. Lets the fp32 path be tested on a desktop GPU.
        inline static bool forceFp32 = false;
    private:

        VkShaderStageFlagBits shaderStage;
        VkShaderModule shaderModule = nullptr;
        const std::vector<char> code = {};
        const std::string filename;

    public:
        explicit ShaderModule(Core & core, const std::string &filename);

        ~ShaderModule() override;

        ShaderModule(const ShaderModule &) = delete;

        ShaderModule &operator=(const ShaderModule &) = delete;

        ShaderModule(ShaderModule &&) = delete;

        ShaderModule &operator=(ShaderModule &&) = delete;

        [[nodiscard]] VkShaderStageFlagBits getShaderStage() const { return shaderStage; }

        [[nodiscard]] VkShaderModule getShaderModuleHandle() const { return shaderModule; }

        [[nodiscard]] const std::vector<char> &getCode() const { return code; }

    protected:

        void init() override;

        void cleanup() override;

    private:
        [[nodiscard]] static VkShaderStageFlagBits findShaderStageForName(const std::string &filename);
    };

    

}
