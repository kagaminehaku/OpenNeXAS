#pragma once

#include <cstdint>
#include <memory>
#include <vector>

namespace nexas {

// Standalone ITU-T T.81 baseline JPEG decoder (SOF0, 8-bit, 1-ch grayscale or 3-ch YCbCr).
// Output is top-down tightly packed: 1 byte/pixel (grayscale) or 3 bytes/pixel (R, G, B).
bool decode_baseline_jpeg(const uint8_t* data, size_t size, int& width, int& height, int& channels,
                          std::vector<uint8_t>& out);

// Majikoi S .nmv overlay animation container (Effect.pac, CWaveDecodeNMV 0x4c2070 / 0x4c2f20).
// Framing: u16 flag, 'GraF' (u32 w, u32 h, u8 bpp, u32 size, payload[size]), then
// zero or more 'GraK' (u32 time_ms, u32 size, payload[size]) chunks.
struct NmvFrame {
    uint32_t time_ms = 0;
    uint32_t offset = 0; // byte offset into NmvFile::data
    uint32_t size = 0;
};

struct NmvFile {
    uint16_t flag = 0; // 0 = zlib+Sub, 3 = zlib+(alpha+JPEG), 4 = raw+(alphaJPEG+colorJPEG)
    int width = 0;
    int height = 0;
    int bpp = 0; // 3 or 4 bytes per pixel
    std::vector<uint8_t> data;
    std::vector<NmvFrame> frames;

    static std::unique_ptr<NmvFile> parse(std::vector<uint8_t> raw);

    // Total playback duration in ms (last frame timestamp + avg frame interval, >= 1).
    uint32_t duration_ms() const;

    // Frame index for elapsed time in ms (loops when `loop` is true, else clamps to last frame).
    int frame_at(int64_t elapsed_ms, bool loop) const;

    // Decode frame `index` to top-down straight BGRA (width * height * 4 bytes).
    // Pixel rules verified from まじこいＳ.exe (0x4c1ca0, 0x4c2c50, 0x4c27e0, 0x456d53):
    //   - Flag 0: zlib -> bottom-up DIB, horizontal Sub byte delta per row, flip Y (no RGB inversion).
    //   - Flag 3: zlib -> (bpp==4: bottom-up Sub alpha + top-down 3-ch JPEG; bpp==3: top-down 3-ch JPEG).
    //   - Flag 4: uncompressed -> (bpp==4: u32 alpha_len + top-down 1-ch alpha JPEG + top-down 3-ch color JPEG;
    //                              bpp==3: top-down 3-ch JPEG).
    //   - JPEG RGB bytes [R_jpg, G_jpg, B_jpg] map directly to DIB/BGRA [B, G, R] without swapping (0x456d53).
    bool decode_frame(int index, std::vector<uint8_t>& out_bgra) const;
};

} // namespace nexas
