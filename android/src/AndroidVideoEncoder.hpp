//
// Modified by Claude Opus 5.5 on 2026-12-15.
//   New file for the Android port (video export without OpenCV/FFmpeg).
//
// H.264 (MP4) encoder for the Android build, on top of the NDK MediaCodec / MediaMuxer API.
// Frames are fed as 8-bit BGR images (the layout the video renderer reads back) and converted to YUV 4:2:0.
#pragma once

#include <cstdint>
#include <string>

struct AMediaCodec;
struct AMediaMuxer;

namespace merutilm::rff2 {
    class AndroidVideoEncoder {
        AMediaCodec *codec = nullptr;
        AMediaMuxer *muxer = nullptr;
        int fd = -1;
        int track = -1;
        bool muxerStarted = false;
        int width = 0;   // encoded size (even)
        int height = 0;
        int stride = 0;  // input buffer layout reported by the encoder
        int sliceHeight = 0;
        bool semiPlanar = true; // NV12 (COLOR_FormatYUV420SemiPlanar) or I420 (COLOR_FormatYUV420Planar)
        double fps = 60;
        int64_t frameIndex = 0;

        void drain(bool endOfStream);

    public:
        AndroidVideoEncoder() = default;
        ~AndroidVideoEncoder();

        AndroidVideoEncoder(const AndroidVideoEncoder &) = delete;
        AndroidVideoEncoder &operator=(const AndroidVideoEncoder &) = delete;

        // bitrate in bits per second
        bool open(const std::string &path, int srcWidth, int srcHeight, double fps, int bitrate);

        // bgr: srcHeight rows of srcWidth * 3 bytes (B, G, R)
        bool write(const uint8_t *bgr, int srcWidth);

        void close();

        [[nodiscard]] bool isOpened() const { return codec != nullptr; }
    };
} // namespace merutilm::rff2
