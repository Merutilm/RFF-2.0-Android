//
// Modified by Claude Opus 5.5 on 2026-12-15.
//   New file for the Android port: H.264/MP4 encoding with the NDK MediaCodec + MediaMuxer API.
//
#include "AndroidVideoEncoder.hpp"

#include <android/log.h>
#include <fcntl.h>
#include <media/NdkMediaCodec.h>
#include <media/NdkMediaFormat.h>
#include <media/NdkMediaMuxer.h>
#include <unistd.h>

#include <algorithm>

#define ENC_LOG(...) __android_log_print(ANDROID_LOG_INFO, "RFF", __VA_ARGS__)
#define ENC_ERR(...) __android_log_print(ANDROID_LOG_ERROR, "RFF", __VA_ARGS__)

namespace merutilm::rff2 {
    namespace {
        // MediaCodecInfo.CodecCapabilities color formats (not exposed as NDK constants).
        //   Planar (I420)     : Y plane, then U plane, then V plane (chroma at half width and half height)
        //   SemiPlanar (NV12) : Y plane, then one plane of interleaved U,V pairs
        // Every hardware encoder accepts at least one of the two; NV12 is tried first (more common).
        constexpr int32_t COLOR_FormatYUV420Planar = 19;
        constexpr int32_t COLOR_FormatYUV420SemiPlanar = 21;
        constexpr int64_t TIMEOUT_US = 10000;

        uint8_t clamp8(const int v) { return static_cast<uint8_t>(std::clamp(v, 0, 255)); }
    } // namespace

    AndroidVideoEncoder::~AndroidVideoEncoder() { close(); }

    bool AndroidVideoEncoder::open(const std::string &path, const int srcWidth, const int srcHeight, const double fps,
                                   const int bitrate) {
        close();
        // 4:2:0 chroma covers 2x2 pixel blocks, so the encoded size must be even (an odd last row/column is dropped)
        width = srcWidth & ~1;
        height = srcHeight & ~1;
        this->fps = fps > 0 ? fps : 60;
        frameIndex = 0;
        if (width < 2 || height < 2) return false;

        codec = AMediaCodec_createEncoderByType("video/avc");
        if (!codec) {
            ENC_ERR("video: no H.264 encoder");
            return false;
        }

        bool configured = false;
        for (const int32_t colorFormat: {COLOR_FormatYUV420SemiPlanar, COLOR_FormatYUV420Planar}) {
            AMediaFormat *format = AMediaFormat_new();
            AMediaFormat_setString(format, AMEDIAFORMAT_KEY_MIME, "video/avc");
            AMediaFormat_setInt32(format, AMEDIAFORMAT_KEY_WIDTH, width);
            AMediaFormat_setInt32(format, AMEDIAFORMAT_KEY_HEIGHT, height);
            AMediaFormat_setInt32(format, AMEDIAFORMAT_KEY_BIT_RATE, bitrate);
            AMediaFormat_setFloat(format, AMEDIAFORMAT_KEY_FRAME_RATE, static_cast<float>(this->fps));
            AMediaFormat_setInt32(format, AMEDIAFORMAT_KEY_I_FRAME_INTERVAL, 1);
            AMediaFormat_setInt32(format, AMEDIAFORMAT_KEY_COLOR_FORMAT, colorFormat);
            const media_status_t st =
                    AMediaCodec_configure(codec, format, nullptr, nullptr, AMEDIACODEC_CONFIGURE_FLAG_ENCODE);
            AMediaFormat_delete(format);
            if (st == AMEDIA_OK) {
                semiPlanar = colorFormat == COLOR_FormatYUV420SemiPlanar;
                configured = true;
                break;
            }
        }
        if (!configured) {
            ENC_ERR("video: encoder rejected %dx%d", width, height);
            close();
            return false;
        }

        // The encoder may want padded rows (stride) and padded planes (slice-height, rows per plane), e.g. aligned to
        // 16. Writing with the plain width would shift every row and plane -> slanted, wrongly colored video.
        stride = width;
        sliceHeight = height;
        if (AMediaFormat *in = AMediaCodec_getInputFormat(codec)) {
            int32_t v = 0;
            if (AMediaFormat_getInt32(in, "stride", &v) && v >= width) stride = v;
            if (AMediaFormat_getInt32(in, "slice-height", &v) && v >= height) sliceHeight = v;
            AMediaFormat_delete(in);
        }

        if (AMediaCodec_start(codec) != AMEDIA_OK) {
            ENC_ERR("video: encoder start failed");
            close();
            return false;
        }

        fd = ::open(path.c_str(), O_CREAT | O_TRUNC | O_RDWR, 0644);
        if (fd < 0) {
            ENC_ERR("video: cannot open %s", path.c_str());
            close();
            return false;
        }
        muxer = AMediaMuxer_new(fd, AMEDIAMUXER_OUTPUT_FORMAT_MPEG_4);
        if (!muxer) {
            ENC_ERR("video: muxer failed");
            close();
            return false;
        }
        ENC_LOG("video: encoding %dx%d %.2f fps %d bps (%s, stride %d, slice %d)", width, height, this->fps, bitrate,
                semiPlanar ? "NV12" : "I420", stride, sliceHeight);
        return true;
    }

    bool AndroidVideoEncoder::write(const uint8_t *bgr, const int srcWidth) {
        if (!codec) return false;

        ssize_t index;
        while ((index = AMediaCodec_dequeueInputBuffer(codec, TIMEOUT_US)) < 0) {
            drain(false);
        }
        size_t capacity = 0;
        uint8_t *buf = AMediaCodec_getInputBuffer(codec, static_cast<size_t>(index), &capacity);
        const size_t ySize = static_cast<size_t>(stride) * sliceHeight;
        const size_t need = ySize + ySize / 2;
        const size_t cStrideSz = static_cast<size_t>(stride / 2);
        const size_t minNeed = semiPlanar ? ySize + static_cast<size_t>(stride) * (height / 2)
                                          : ySize + cStrideSz * (sliceHeight / 2) + cStrideSz * (height / 2);
        if (!buf || capacity < minNeed) {
            ENC_ERR("video: input buffer too small (%zu < %zu)", capacity, need);
            return false;
        }

        // BGR -> YUV 4:2:0, BT.601 limited ("TV") range, integer form with 8-bit fixed point coefficients:
        //   Y = ( 66 R + 129 G +  25 B + 128) / 256 +  16      (16..235)
        //   U = (-38 R -  74 G + 112 B + 128) / 256 + 128      (16..240)
        //   V = (112 R -  94 G -  18 B + 128) / 256 + 128
        // (+128 rounds the division by 256 to nearest.) Y is computed for every pixel; U and V once per 2x2 block
        // from the average of its four pixels.
        uint8_t *yPlane = buf;
        uint8_t *uvPlane = buf + ySize;
        const int cStride = stride / 2;
        uint8_t *uPlane = buf + ySize;
        uint8_t *vPlane = uPlane + static_cast<size_t>(cStride) * (sliceHeight / 2);
        const size_t srcStride = static_cast<size_t>(srcWidth) * 3;

        for (int y = 0; y < height; ++y) {
            const uint8_t *row = bgr + srcStride * y;
            uint8_t *yRow = yPlane + static_cast<size_t>(stride) * y;
            for (int x = 0; x < width; ++x) {
                const int b = row[x * 3], g = row[x * 3 + 1], r = row[x * 3 + 2];
                yRow[x] = clamp8(((66 * r + 129 * g + 25 * b + 128) >> 8) + 16);
            }
        }
        for (int y = 0; y < height / 2; ++y) {
            const uint8_t *r0 = bgr + srcStride * (2 * y);
            const uint8_t *r1 = r0 + srcStride;
            for (int x = 0; x < width / 2; ++x) {
                int b = 0, g = 0, r = 0;
                for (const uint8_t *p: {r0 + x * 6, r0 + x * 6 + 3, r1 + x * 6, r1 + x * 6 + 3}) {
                    b += p[0];
                    g += p[1];
                    r += p[2];
                }
                b >>= 2;
                g >>= 2;
                r >>= 2;
                const uint8_t u = clamp8(((-38 * r - 74 * g + 112 * b + 128) >> 8) + 128);
                const uint8_t v = clamp8(((112 * r - 94 * g - 18 * b + 128) >> 8) + 128);
                if (semiPlanar) {
                    uint8_t *p = uvPlane + static_cast<size_t>(stride) * y + x * 2;
                    p[0] = u;
                    p[1] = v;
                } else {
                    uPlane[static_cast<size_t>(cStride) * y + x] = u;
                    vPlane[static_cast<size_t>(cStride) * y + x] = v;
                }
            }
        }

        // presentation time in microseconds: frame n is shown at n / fps seconds
        const auto pts = static_cast<uint64_t>(static_cast<double>(frameIndex) * 1000000.0 / fps);
        ++frameIndex;
        AMediaCodec_queueInputBuffer(codec, static_cast<size_t>(index), 0, std::min(need, capacity), pts, 0);
        drain(false);
        return true;
    }

    // Moves encoded frames from the codec to the MP4 muxer. The muxer can only start once the codec has reported
    // its output format (it contains the SPS/PPS the MP4 header needs), so the track is added at
    // OUTPUT_FORMAT_CHANGED. CODEC_CONFIG buffers carry that same SPS/PPS again and are skipped.
    // endOfStream = true: keep waiting until the codec returns the END_OF_STREAM buffer.
    void AndroidVideoEncoder::drain(const bool endOfStream) {
        for (;;) {
            AMediaCodecBufferInfo info{};
            const ssize_t index = AMediaCodec_dequeueOutputBuffer(codec, &info, endOfStream ? TIMEOUT_US * 10 : 0);
            if (index == AMEDIACODEC_INFO_TRY_AGAIN_LATER) {
                if (!endOfStream) return;
                continue;
            }
            if (index == AMEDIACODEC_INFO_OUTPUT_FORMAT_CHANGED) {
                AMediaFormat *format = AMediaCodec_getOutputFormat(codec);
                track = static_cast<int>(AMediaMuxer_addTrack(muxer, format));
                AMediaFormat_delete(format);
                AMediaMuxer_start(muxer);
                muxerStarted = true;
                continue;
            }
            if (index < 0) continue; // AMEDIACODEC_INFO_OUTPUT_BUFFERS_CHANGED

            size_t size = 0;
            uint8_t *data = AMediaCodec_getOutputBuffer(codec, static_cast<size_t>(index), &size);
            if ((info.flags & AMEDIACODEC_BUFFER_FLAG_CODEC_CONFIG) != 0) info.size = 0; // already in the format
            if (info.size > 0 && muxerStarted && data) {
                AMediaMuxer_writeSampleData(muxer, static_cast<size_t>(track), data, &info);
            }
            AMediaCodec_releaseOutputBuffer(codec, static_cast<size_t>(index), false);
            if ((info.flags & AMEDIACODEC_BUFFER_FLAG_END_OF_STREAM) != 0) return;
        }
    }

    // Sends an empty END_OF_STREAM input buffer, drains the remaining frames, then finalizes the MP4 (moov atom).
    // Without the muxer stop the file is not playable.
    void AndroidVideoEncoder::close() {
        if (codec) {
            if (muxer) {
                ssize_t index;
                int tries = 0;
                while ((index = AMediaCodec_dequeueInputBuffer(codec, TIMEOUT_US)) < 0 && tries++ < 500) {
                    drain(false);
                }
                if (index >= 0) {
                    const auto pts = static_cast<uint64_t>(static_cast<double>(frameIndex) * 1000000.0 / fps);
                    AMediaCodec_queueInputBuffer(codec, static_cast<size_t>(index), 0, 0, pts,
                                                 AMEDIACODEC_BUFFER_FLAG_END_OF_STREAM);
                    drain(true);
                }
            }
            AMediaCodec_stop(codec);
            AMediaCodec_delete(codec);
            codec = nullptr;
        }
        if (muxer) {
            if (muxerStarted) AMediaMuxer_stop(muxer);
            AMediaMuxer_delete(muxer);
            muxer = nullptr;
        }
        if (fd >= 0) {
            ::close(fd);
            fd = -1;
        }
        muxerStarted = false;
        track = -1;
    }
} // namespace merutilm::rff2
