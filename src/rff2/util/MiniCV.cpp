//
// Modified by Claude Opus 5.5 on 2026-12-15.
//   New file for the Android port: PNG reading/writing for MiniCV on top of stb.
//
#include "MiniCV.hpp"

#include <cstdio>
#include <vector>

#include <stb_image.h>
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <stb_image_write.h>

namespace cv {
    Mat imread(const std::string &path, int) {
        int w = 0, h = 0, c = 0;
        stbi_us *px = stbi_load_16(path.c_str(), &w, &h, &c, 4);
        if (!px) return {};
        Mat m(h, w, CV_16UC4);
        std::memcpy(m.data, px, static_cast<size_t>(w) * h * 8);
        stbi_image_free(px);
        auto *p = reinterpret_cast<uint16_t *>(m.data);
        for (size_t i = 0, n = static_cast<size_t>(w) * h; i < n; ++i) std::swap(p[i * 4], p[i * 4 + 2]);
        return m;
    }

    static uint32_t crc32(const uint8_t *buf, size_t len, uint32_t crc = 0) {
        static uint32_t table[256];
        static bool init = false;
        if (!init) {
            for (uint32_t i = 0; i < 256; ++i) {
                uint32_t c = i;
                for (int k = 0; k < 8; ++k) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
                table[i] = c;
            }
            init = true;
        }
        crc = ~crc;
        for (size_t i = 0; i < len; ++i) crc = table[(crc ^ buf[i]) & 0xFF] ^ (crc >> 8);
        return ~crc;
    }

    static void putBE32(std::vector<uint8_t> &v, uint32_t x) {
        v.push_back(x >> 24); v.push_back(x >> 16); v.push_back(x >> 8); v.push_back(x);
    }

    static void putChunk(std::vector<uint8_t> &out, const char *type, const uint8_t *data, size_t len) {
        putBE32(out, static_cast<uint32_t>(len));
        const size_t start = out.size();
        out.insert(out.end(), type, type + 4);
        out.insert(out.end(), data, data + len);
        putBE32(out, crc32(out.data() + start, out.size() - start));
    }

    bool imwrite(const std::string &path, const Mat &img) {
        if (img.empty()) return false;
        const int ch = img.channels();
        if (img.depthBytes() == 1) {
            std::vector<uint8_t> rgb(img.total() * ch);
            for (size_t i = 0; i < img.total(); ++i) {
                for (int k = 0; k < ch; ++k) rgb[i * ch + k] = img.data[i * ch + k];
                if (ch >= 3) std::swap(rgb[i * ch], rgb[i * ch + 2]);
            }
            return stbi_write_png(path.c_str(), img.cols, img.rows, ch, rgb.data(), img.cols * ch) != 0;
        }
        // 16-bit PNG: stb_image_write only writes 8-bit PNGs, so the file is assembled by hand:
    //   signature, IHDR (size, bit depth 16, color type), IDAT (zlib-compressed rows, each prefixed with filter
    //   byte 0 = none), IEND. PNG stores 16-bit samples big-endian; every chunk ends with a CRC-32 of type + data.
        const int colorType = ch == 4 ? 6 : ch == 3 ? 2 : ch == 2 ? 4 : 0;
        const size_t rowBytes = static_cast<size_t>(img.cols) * ch * 2;
        std::vector<uint8_t> raw(static_cast<size_t>(img.rows) * (rowBytes + 1));
        const auto *src = reinterpret_cast<const uint16_t *>(img.data);
        size_t o = 0;
        for (int y = 0; y < img.rows; ++y) {
            raw[o++] = 0; // filter: none
            for (int x = 0; x < img.cols; ++x) {
                uint16_t v[4];
                for (int k = 0; k < ch; ++k) v[k] = src[(static_cast<size_t>(y) * img.cols + x) * ch + k];
                if (ch >= 3) std::swap(v[0], v[2]);
                for (int k = 0; k < ch; ++k) {
                    raw[o++] = static_cast<uint8_t>(v[k] >> 8);
                    raw[o++] = static_cast<uint8_t>(v[k] & 0xFF);
                }
            }
        }
        int zlen = 0;
        unsigned char *z = stbi_zlib_compress(raw.data(), static_cast<int>(raw.size()), &zlen, 5);
        if (!z) return false;
        std::vector<uint8_t> out = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
        std::vector<uint8_t> ihdr;
        putBE32(ihdr, static_cast<uint32_t>(img.cols));
        putBE32(ihdr, static_cast<uint32_t>(img.rows));
        ihdr.push_back(16); ihdr.push_back(static_cast<uint8_t>(colorType));
        ihdr.push_back(0); ihdr.push_back(0); ihdr.push_back(0);
        putChunk(out, "IHDR", ihdr.data(), ihdr.size());
        putChunk(out, "IDAT", z, static_cast<size_t>(zlen));
        putChunk(out, "IEND", nullptr, 0);
        STBIW_FREE(z);
        FILE *f = std::fopen(path.c_str(), "wb");
        if (!f) return false;
        const bool ok = std::fwrite(out.data(), 1, out.size(), f) == out.size();
        std::fclose(f);
        return ok;
    }
} // namespace cv
