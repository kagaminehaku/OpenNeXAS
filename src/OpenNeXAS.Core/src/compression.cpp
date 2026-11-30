#include "compression.h"
#include <algorithm>
#include <functional>
#include <stdexcept>
#include <cstring>

namespace nexas {

std::vector<uint8_t> lzss_decompress(const uint8_t* src, size_t src_size, size_t dst_size) {
    std::vector<uint8_t> dst(dst_size);
    uint8_t ring[0x1000];
    std::fill_n(ring, 0x1000, (uint8_t)0);
    int ring_pos = 0xFEE;
    size_t si = 0, di = 0;

    while (di < dst_size && si < src_size) {
        uint8_t flags = src[si++];
        for (int bit = 0; bit < 8 && di < dst_size && si < src_size; ++bit) {
            if (flags & (1 << bit)) {
                uint8_t b = src[si++];
                dst[di++] = b;
                ring[ring_pos] = b;
                ring_pos = (ring_pos + 1) & 0xFFF;
            } else {
                if (si + 1 >= src_size) break;
                uint8_t lo = src[si++];
                uint8_t hi = src[si++];
                int offset = lo | ((hi & 0xF0) << 4);
                int count = (hi & 0x0F) + 3;
                for (int j = 0; j < count && di < dst_size; ++j) {
                    uint8_t b = ring[(offset + j) & 0xFFF];
                    dst[di++] = b;
                    ring[ring_pos] = b;
                    ring_pos = (ring_pos + 1) & 0xFFF;
                }
            }
        }
    }
    return dst;
}

// MSB bit stream, matching GARbro's MsbBitStream
class MsbBitStream {
    const uint8_t* data_;
    size_t size_;
    size_t pos_ = 0;
    int cache_ = 0;
    int bits_left_ = 0;

public:
    MsbBitStream(const uint8_t* data, size_t size) : data_(data), size_(size) {}

    int get_bits(int count) {
        int val = 0;
        while (count > 0) {
            if (bits_left_ == 0) {
                if (pos_ >= size_) return -1;
                cache_ = data_[pos_++];
                bits_left_ = 8;
            }
            int take = std::min(count, bits_left_);
            int shift = bits_left_ - take;
            val = (val << take) | ((cache_ >> shift) & ((1 << take) - 1));
            bits_left_ -= take;
            count -= take;
        }
        return val;
    }
};

// Huffman decoder matching GARbro's HuffmanDecompressor exactly:
// - MSB bit stream
// - Tree: bit=1 → internal node (recurse left, then right); bit=0 → leaf (8-bit value)
// - Decode: bit=1 → go right; bit=0 → go left
std::vector<uint8_t> huffman_decode(const uint8_t* src, size_t src_size, size_t dst_size) {
    if (src_size < 2 || dst_size == 0) return {};

    MsbBitStream bits(src, src_size);

    constexpr int TreeSize = 512;
    uint16_t lhs[TreeSize] = {};
    uint16_t rhs[TreeSize] = {};
    uint16_t token = 256;

    std::function<uint16_t()> create_tree = [&]() -> uint16_t {
        int bit = bits.get_bits(1);
        if (bit < 0)
            return 0;
        if (bit != 0) {
            uint16_t v = token++;
            if (v >= TreeSize)
                return 0;
            lhs[v] = create_tree();
            rhs[v] = create_tree();
            return v;
        } else {
            int val = bits.get_bits(8);
            return val < 0 ? 0 : (uint16_t)val;
        }
    };

    uint16_t root = create_tree();

    std::vector<uint8_t> dst(dst_size);
    for (size_t di = 0; di < dst_size; ++di) {
        uint16_t symbol = root;
        while (symbol >= 0x100) {
            int bit = bits.get_bits(1);
            if (bit < 0) return dst;
            symbol = bit != 0 ? rhs[symbol] : lhs[symbol];
        }
        dst[di] = (uint8_t)symbol;
    }
    return dst;
}

// Deflate decompression using zlib
#ifdef HAS_ZLIB
#include <zlib.h>
std::vector<uint8_t> deflate_decompress(const uint8_t* src, size_t src_size, size_t dst_size) {
    std::vector<uint8_t> dst(dst_size);
    z_stream strm = {};
    if (inflateInit(&strm) != Z_OK) return {};

    strm.next_in = const_cast<Bytef*>(src);
    strm.avail_in = (uInt)src_size;
    strm.next_out = dst.data();
    strm.avail_out = (uInt)dst_size;

    int ret = inflate(&strm, Z_FINISH);
    inflateEnd(&strm);

    if (ret != Z_STREAM_END && ret != Z_OK) {
        dst.resize(strm.total_out);
    }
    return dst;
}
#else
std::vector<uint8_t> deflate_decompress(const uint8_t* src, size_t src_size, size_t dst_size) {
    (void)src; (void)src_size; (void)dst_size;
    return {};
}
#endif

} // namespace nexas
