//
// Modified by Claude Opus 5.5 on 2026-12-15.
//   New file for the Android port: replaces OpenCV, which has no NDK build here.
//
// Minimal OpenCV replacement (cv::Mat / imread / imwrite / cvtColor) built on stb.
// Only the subset RFF uses: 8/16-bit, 3/4 channel images, PNG IO.
#pragma once
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>

namespace cv {
    constexpr int CV_8U = 0;
    constexpr int CV_16U = 2;
    constexpr int CV_8UC3 = CV_8U | (2 << 3);
    constexpr int CV_8UC4 = CV_8U | (3 << 3);
    constexpr int CV_16UC4 = CV_16U | (3 << 3);
    constexpr int IMREAD_UNCHANGED = -1;
    constexpr int COLOR_RGBA2BGRA = 0;

    class Mat {
        std::shared_ptr<uint8_t[]> owner;

    public:
        int rows = 0;
        int cols = 0;
        int type = 0;
        uint8_t *data = nullptr;

        Mat() = default;

        Mat(const int rows, const int cols, const int type) : rows(rows), cols(cols), type(type) {
            const size_t bytes = static_cast<size_t>(rows) * cols * elemSize();
            owner = std::shared_ptr<uint8_t[]>(new uint8_t[bytes]());
            data = owner.get();
        }

        Mat(const int rows, const int cols, const int type, void *external) :
            rows(rows), cols(cols), type(type), data(static_cast<uint8_t *>(external)) {}

        static Mat zeros(const int rows, const int cols, const int type) { return {rows, cols, type}; }

        [[nodiscard]] int channels() const { return (type >> 3) + 1; }
        [[nodiscard]] int depthBytes() const { return (type & 7) == CV_16U ? 2 : 1; }
        [[nodiscard]] size_t elemSize() const { return static_cast<size_t>(channels()) * depthBytes(); }
        [[nodiscard]] bool empty() const { return data == nullptr || rows == 0 || cols == 0; }
        [[nodiscard]] size_t total() const { return static_cast<size_t>(rows) * cols; }
    };

    // Swap channel 0 and 2 in place (RGBA <-> BGRA).
    inline void cvtColor(const Mat &src, Mat &dst, int /*code*/) {
        if (dst.data != src.data) dst = src;
        const size_t n = src.total();
        const int ch = src.channels();
        if (ch < 3) return;
        if (src.depthBytes() == 2) {
            auto *p = reinterpret_cast<uint16_t *>(dst.data);
            for (size_t i = 0; i < n; ++i) std::swap(p[i * ch], p[i * ch + 2]);
        } else {
            auto *p = dst.data;
            for (size_t i = 0; i < n; ++i) std::swap(p[i * ch], p[i * ch + 2]);
        }
    }

    // Reads PNG/JPG etc. Returns CV_16UC4 in BGRA channel order (like OpenCV UNCHANGED for 4ch images).
    Mat imread(const std::string &path, int flags = IMREAD_UNCHANGED);

    // Writes PNG. Input is BGRA/BGR in OpenCV order. 16-bit is written as 16-bit PNG.
    bool imwrite(const std::string &path, const Mat &img);
} // namespace cv

// OpenCV exposes these as global macros
using cv::CV_8UC3;
using cv::CV_8UC4;
using cv::CV_16UC4;
using cv::CV_8U;
using cv::CV_16U;
