//
// Created by Merutilm on 2025-08-31.
// Modified by Claude Opus 5.5 on 2026-12-15.
//   Android port: GTK is included on desktop Linux only (the NDK defines __linux__ too).
//

#pragma once
#include <vulkan/vulkan.h>
#include <stb_image.h>
#include <glm/glm.hpp>

#include <cmath>
#include <numeric>
#include <string>
#include <format>
#include <cstdint>
#include <numbers>

#include <utility>
#include <memory>
#include <cstddef>
#include <algorithm>

#include <optional>
#include <functional>
#include <variant>

#include <thread>
#include <condition_variable>
#include <mutex>
#include <locale>
#include <chrono>

#include <vector>
#include <array>
#include <list>
#include <span>
#include <unordered_map>
#include <unordered_set>

#include <iostream>
#include <filesystem>

#ifdef _WIN32
#include <windows.h>
#endif
// __linux__ is also defined by the Android NDK, which has no GTK.
#if defined(__linux__) && !defined(__ANDROID__)
#include <gtk/gtk.h>
#endif

#define GLFW_INCLUDE_VULKAN
#include <GLFW/glfw3.h>
#include <vulkan-helper/base/exception.hpp>