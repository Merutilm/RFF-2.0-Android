//
// Created by Merutilm on 7/4/26.
// Modified by Claude Opus 5.5 on 2026-12-15.
//   Android port: virtual executable path inside the app's data directory.
//

#pragma once
#include <filesystem>

#include "vulkan-helper/base/exception.hpp"

#ifdef _WIN32
#include <windows.h>
#elif defined(__ANDROID__)
// nothing
#elif __linux__
#include <limits.h>
#include <unistd.h>
#elif __APPLE__
#include <mach-o/dyld.h>
#include <vector>
#endif

namespace merutilm::vkh::ExecutableUtils {

#ifdef __ANDROID__
    // Android has no meaningful executable path. The app sets a virtual one (<filesDir>/bin/RFF) so that
    // relative lookups such as "../res" and "../shaders" resolve inside the app's data directory.
    inline std::filesystem::path androidExecutablePath = "/data/local/tmp/bin/RFF";
#endif

    inline std::filesystem::path getExecutablePath() {
#ifdef __ANDROID__
        return androidExecutablePath;
#elif defined(_WIN32)

        std::string buffer(MAX_PATH, '\0');

        DWORD len = GetModuleFileName(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));

        if (len == 0)
            throw exception_init("failed to load executable path");

        buffer.resize(len);
        return std::filesystem::path(buffer);

#elif __linux__

        char buffer[PATH_MAX];

        const ssize_t len = readlink("/proc/self/exe", buffer, sizeof(buffer) - 1);

        if (len == -1)
            throw exception_init("failed to load executable path");

        buffer[len] = '\0';
        return std::filesystem::path(buffer);

#elif __APPLE__

        uint32_t size = 0;
        _NSGetExecutablePath(nullptr, &size);

        std::vector<char> buffer(size);

        if (_NSGetExecutablePath(buffer.data(), &size) != 0)
            throw exception_init("failed to load executable path");

        return std::filesystem::canonical(buffer.data());

#else

#error Unsupported platform

#endif
    }

    inline std::filesystem::path getExecutableDirectory() { return getExecutablePath().parent_path(); }

}
