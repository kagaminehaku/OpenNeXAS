#include "nmv.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <zlib.h>

namespace nexas {

namespace {

std::vector<uint8_t> zlib_inflate_all(const uint8_t* src, size_t src_size, size_t hint = 0) {
    if (!src || src_size == 0) return {};
    z_stream strm = {};
    if (inflateInit(&strm) != Z_OK) return {};
    strm.next_in = const_cast<Bytef*>(src);
    strm.avail_in = static_cast<uInt>(src_size);

    std::vector<uint8_t> out;
    out.resize(std::max<size_t>(hint, std::max<size_t>(src_size * 4, 4096)));
    int ret = Z_OK;
    while (ret == Z_OK) {
        if (strm.total_out >= out.size()) out.resize(out.size() * 2);
        strm.next_out = out.data() + strm.total_out;
        strm.avail_out = static_cast<uInt>(out.size() - strm.total_out);
        ret = inflate(&strm, Z_NO_FLUSH);
    }
    size_t produced = strm.total_out;
    inflateEnd(&strm);
    if (ret != Z_STREAM_END) return {};
    out.resize(produced);
    return out;
}

inline uint16_t rd_le16(const uint8_t* p) { return static_cast<uint16_t>(p[0] | (p[1] << 8)); }
inline uint32_t rd_le32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0] | (p[1] << 8) | (p[2] << 16) | (static_cast<uint32_t>(p[3]) << 24));
}
inline uint16_t rd_be16(const uint8_t* p) { return static_cast<uint16_t>((p[0] << 8) | p[1]); }
inline uint8_t clamp8(int v) { return static_cast<uint8_t>(v < 0 ? 0 : (v > 255 ? 255 : v)); }

// Standard JPEG zigzag -> natural 8x8 index map.
constexpr uint8_t kZigZag[64] = {
     0,  1,  8, 16,  9,  2,  3, 10,
    17, 24, 32, 25, 18, 11,  4,  5,
    12, 19, 26, 33, 40, 48, 41, 34,
    27, 20, 13,  6,  7, 14, 21, 28,
    35, 42, 49, 56, 57, 50, 43, 36,
    29, 22, 15, 23, 30, 37, 44, 51,
    58, 59, 52, 45, 38, 31, 39, 46,
    53, 60, 61, 54, 47, 55, 62, 63,
};

struct HuffTable {
    bool valid = false;
    int16_t fast_sym[256] = {};
    uint8_t fast_len[256] = {};
    int32_t maxcode[18] = {};
    int32_t valoffset[18] = {};
    uint8_t symbols[256] = {};
    int total = 0;

    bool build(const uint8_t bits[16], const uint8_t* vals, int count) {
        if (count < 0 || count > 256) return false;
        std::memset(fast_sym, -1, sizeof(fast_sym));
        std::memset(fast_len, 0, sizeof(fast_len));
        total = count;
        if (count > 0) std::memcpy(symbols, vals, static_cast<size_t>(count));

        int code = 0;
        int idx = 0;
        for (int len = 1; len <= 16; ++len) {
            int n = bits[len - 1];
            if (idx + n > count) return false;
            if (n > 0) {
                valoffset[len] = idx - code;
                if (len <= 8) {
                    int shift = 8 - len;
                    for (int i = 0; i < n; ++i) {
                        int base = (code + i) << shift;
                        int span = 1 << shift;
                        uint8_t sym = symbols[idx + i];
                        for (int j = 0; j < span; ++j) {
                            fast_sym[base + j] = sym;
                            fast_len[base + j] = static_cast<uint8_t>(len);
                        }
                    }
                }
                code += n;
                idx += n;
                maxcode[len] = code - 1;
            } else {
                maxcode[len] = -1;
                valoffset[len] = 0;
            }
            code <<= 1;
        }
        maxcode[17] = 0x7fffffff;
        valid = true;
        return true;
    }
};

struct BitReader {
    const uint8_t* ptr = nullptr;
    const uint8_t* end = nullptr;
    uint32_t buf = 0;
    int bits = 0;
    bool eof_marker = false;

    void fill() {
        while (bits <= 24) {
            if (ptr >= end || eof_marker) {
                buf <<= 8;
                bits += 8;
                continue;
            }
            uint8_t b = *ptr++;
            if (b == 0xFF) {
                while (ptr < end && *ptr == 0xFF) ++ptr;
                if (ptr >= end) {
                    eof_marker = true;
                    buf <<= 8;
                    bits += 8;
                    continue;
                }
                uint8_t m = *ptr++;
                if (m != 0x00) {
                    // Hit a marker (RSTm / EOI / etc.); back up so outer loop can see it.
                    ptr -= 2;
                    eof_marker = true;
                    buf <<= 8;
                    bits += 8;
                    continue;
                }
            }
            buf = (buf << 8) | b;
            bits += 8;
        }
    }

    int peek8() {
        if (bits < 8) fill();
        return static_cast<int>((buf >> (bits - 8)) & 0xFF);
    }

    int get_bits(int n) {
        if (n == 0) return 0;
        if (bits < n) fill();
        bits -= n;
        return static_cast<int>((buf >> bits) & ((1u << n) - 1u));
    }

    int decode_huff(const HuffTable& t) {
        if (bits < 16) fill();
        int top8 = static_cast<int>((buf >> (bits - 8)) & 0xFF);
        uint8_t fl = t.fast_len[top8];
        if (fl != 0) {
            bits -= fl;
            return t.fast_sym[top8];
        }
        int code = 0;
        for (int len = 1; len <= 16; ++len) {
            if (bits < 1) fill();
            --bits;
            code = (code << 1) | static_cast<int>((buf >> bits) & 1u);
            if (code <= t.maxcode[len]) {
                int idx = code + t.valoffset[len];
                if (idx >= 0 && idx < t.total) return t.symbols[idx];
                return -1;
            }
        }
        return -1;
    }

    void align_and_consume_restart() {
        bits = 0;
        buf = 0;
        eof_marker = false;
        while (ptr + 1 < end && *ptr == 0xFF && ptr[1] == 0xFF) ++ptr;
        if (ptr + 1 < end && ptr[0] == 0xFF && ptr[1] >= 0xD0 && ptr[1] <= 0xD7)
            ptr += 2;
    }
};

inline int extend_sign(int v, int nbits) {
    if (nbits <= 0) return 0;
    int vt = 1 << (nbits - 1);
    return v < vt ? v + ((-1 << nbits) + 1) : v;
}

// Loeffler / libjpeg-style integer 8x8 IDCT (13-bit fixed point, matches libjpeg jpeg_idct_islow).
void idct_8x8(const int16_t coeff[64], uint8_t* out, int stride) {
    constexpr int C1 = 2446;   // fix(0.298631336)
    constexpr int C2 = 3196;   // fix(0.390180644)
    constexpr int C3 = 4433;   // fix(0.541196100)
    constexpr int C4 = 6270;   // fix(0.765366865)
    constexpr int C5 = 7373;   // fix(0.899976223)
    constexpr int C6 = 9633;   // fix(1.175875602)
    constexpr int C7 = 12299;  // fix(1.501321110)
    constexpr int C8 = 15137;  // fix(1.847759065)
    constexpr int C9 = 16069;  // fix(1.961570560)
    constexpr int C10 = 16819; // fix(2.053119869)
    constexpr int C11 = 20995; // fix(2.562915447)
    constexpr int C12 = 25172; // fix(3.072711026)

    int ws[64];
    // Pass 1: columns
    for (int x = 0; x < 8; ++x) {
        const int16_t* c = coeff + x;
        if (c[8] == 0 && c[16] == 0 && c[24] == 0 && c[32] == 0 && c[40] == 0 && c[48] == 0 && c[56] == 0) {
            int dc = c[0] << 2;
            for (int y = 0; y < 8; ++y) ws[y * 8 + x] = dc;
            continue;
        }
        int z2 = c[16], z3 = c[48];
        int z1 = (z2 + z3) * C3;
        int tmp2 = z1 - z3 * C8;
        int tmp3 = z1 + z2 * C4;

        z2 = c[0]; z3 = c[32];
        int tmp0 = (z2 + z3) << 13;
        int tmp1 = (z2 - z3) << 13;

        int tmp10 = tmp0 + tmp3;
        int tmp13 = tmp0 - tmp3;
        int tmp11 = tmp1 + tmp2;
        int tmp12 = tmp1 - tmp2;

        int d0 = c[56], d1 = c[40], d2 = c[24], d3 = c[8];
        z1 = d0 + d3;
        z2 = d1 + d2;
        z3 = d0 + d2;
        int z4 = d1 + d3;
        int z5 = (z3 + z4) * C6;

        d0 = d0 * C1;
        d1 = d1 * C10;
        d2 = d2 * C12;
        d3 = d3 * C7;
        z1 = z1 * (-C5);
        z2 = z2 * (-C11);
        z3 = z3 * (-C9);
        z4 = z4 * (-C2);
        z3 += z5;
        z4 += z5;

        int t0 = d0 + z1 + z3;
        int t1 = d1 + z2 + z4;
        int t2 = d2 + z2 + z3;
        int t3 = d3 + z1 + z4;

        ws[0 * 8 + x] = (tmp10 + t3 + (1 << 10)) >> 11;
        ws[7 * 8 + x] = (tmp10 - t3 + (1 << 10)) >> 11;
        ws[1 * 8 + x] = (tmp11 + t2 + (1 << 10)) >> 11;
        ws[6 * 8 + x] = (tmp11 - t2 + (1 << 10)) >> 11;
        ws[2 * 8 + x] = (tmp12 + t1 + (1 << 10)) >> 11;
        ws[5 * 8 + x] = (tmp12 - t1 + (1 << 10)) >> 11;
        ws[3 * 8 + x] = (tmp13 + t0 + (1 << 10)) >> 11;
        ws[4 * 8 + x] = (tmp13 - t0 + (1 << 10)) >> 11;
    }

    // Pass 2: rows
    for (int y = 0; y < 8; ++y) {
        const int* r = ws + y * 8;
        uint8_t* dst = out + y * stride;
        if (r[1] == 0 && r[2] == 0 && r[3] == 0 && r[4] == 0 && r[5] == 0 && r[6] == 0 && r[7] == 0) {
            uint8_t dc = clamp8(((r[0] + 16) >> 5) + 128);
            std::memset(dst, dc, 8);
            continue;
        }
        int z2 = r[2], z3 = r[6];
        int z1 = (z2 + z3) * C3;
        int tmp2 = z1 - z3 * C8;
        int tmp3 = z1 + z2 * C4;

        int tmp0 = (r[0] + r[4]) << 13;
        int tmp1 = (r[0] - r[4]) << 13;

        int tmp10 = tmp0 + tmp3;
        int tmp13 = tmp0 - tmp3;
        int tmp11 = tmp1 + tmp2;
        int tmp12 = tmp1 - tmp2;

        int d0 = r[7], d1 = r[5], d2 = r[3], d3 = r[1];
        z1 = d0 + d3;
        z2 = d1 + d2;
        z3 = d0 + d2;
        int z4 = d1 + d3;
        int z5 = (z3 + z4) * C6;

        d0 = d0 * C1;
        d1 = d1 * C10;
        d2 = d2 * C12;
        d3 = d3 * C7;
        z1 = z1 * (-C5);
        z2 = z2 * (-C11);
        z3 = z3 * (-C9);
        z4 = z4 * (-C2);
        z3 += z5;
        z4 += z5;

        int t0 = d0 + z1 + z3;
        int t1 = d1 + z2 + z4;
        int t2 = d2 + z2 + z3;
        int t3 = d3 + z1 + z4;

        dst[0] = clamp8(((tmp10 + t3 + (1 << 17)) >> 18) + 128);
        dst[7] = clamp8(((tmp10 - t3 + (1 << 17)) >> 18) + 128);
        dst[1] = clamp8(((tmp11 + t2 + (1 << 17)) >> 18) + 128);
        dst[6] = clamp8(((tmp11 - t2 + (1 << 17)) >> 18) + 128);
        dst[2] = clamp8(((tmp12 + t1 + (1 << 17)) >> 18) + 128);
        dst[5] = clamp8(((tmp12 - t1 + (1 << 17)) >> 18) + 128);
        dst[3] = clamp8(((tmp13 + t0 + (1 << 17)) >> 18) + 128);
        dst[4] = clamp8(((tmp13 - t0 + (1 << 17)) >> 18) + 128);
    }
}

struct CompInfo {
    uint8_t id = 0;
    int h = 1, v = 1;
    uint8_t qid = 0;
    uint8_t dc_id = 0, ac_id = 0;
    int dc_pred = 0;
    int plane_w = 0, plane_h = 0;
    std::vector<uint8_t> plane;
};

} // namespace

bool decode_baseline_jpeg(const uint8_t* data, size_t size, int& width, int& height, int& channels,
                          std::vector<uint8_t>& out) {
    width = height = channels = 0;
    out.clear();
    if (!data || size < 4 || data[0] != 0xFF || data[1] != 0xD8) return false;

    uint16_t quant[4][64] = {};
    bool quant_valid[4] = {};
    HuffTable dc_huff[4], ac_huff[4];
    CompInfo comps[3];
    int ncomp = 0;
    int w = 0, h = 0;
    int hmax = 1, vmax = 1;
    int restart_interval = 0;
    bool got_sof = false;
    bool got_sos = false;

    size_t pos = 2;
    while (pos + 1 < size) {
        if (data[pos] != 0xFF) { ++pos; continue; }
        while (pos < size && data[pos] == 0xFF) ++pos;
        if (pos >= size) break;
        uint8_t marker = data[pos++];

        if (marker == 0xD9) break; // EOI
        if (marker == 0x00 || (marker >= 0xD0 && marker <= 0xD8) || marker == 0x01) continue;

        if (pos + 2 > size) return false;
        uint16_t seg_len = rd_be16(data + pos);
        if (seg_len < 2 || pos + seg_len > size) return false;
        const uint8_t* seg = data + pos + 2;
        size_t payload_len = seg_len - 2;
        pos += seg_len;

        if (marker == 0xDB) { // DQT
            size_t p = 0;
            while (p < payload_len) {
                uint8_t pq_tq = seg[p++];
                int pq = pq_tq >> 4;
                int tq = pq_tq & 0x0F;
                if (pq != 0 || tq >= 4 || p + 64 > payload_len) return false;
                for (int i = 0; i < 64; ++i) quant[tq][i] = seg[p + i];
                quant_valid[tq] = true;
                p += 64;
            }
        } else if (marker == 0xC4) { // DHT
            size_t p = 0;
            while (p < payload_len) {
                if (p + 17 > payload_len) return false;
                uint8_t tc_th = seg[p++];
                int tc = tc_th >> 4;
                int th = tc_th & 0x0F;
                if (tc > 1 || th >= 4) return false;
                const uint8_t* bits = seg + p;
                p += 16;
                int count = 0;
                for (int i = 0; i < 16; ++i) count += bits[i];
                if (p + static_cast<size_t>(count) > payload_len) return false;
                HuffTable& ht = (tc == 0) ? dc_huff[th] : ac_huff[th];
                if (!ht.build(bits, seg + p, count)) return false;
                p += static_cast<size_t>(count);
            }
        } else if (marker == 0xDD) { // DRI
            if (payload_len < 2) return false;
            restart_interval = rd_be16(seg);
        } else if (marker == 0xC0) { // SOF0 baseline
            if (payload_len < 6) return false;
            uint8_t precision = seg[0];
            h = rd_be16(seg + 1);
            w = rd_be16(seg + 3);
            ncomp = seg[5];
            if (precision != 8 || w <= 0 || h <= 0 || (ncomp != 1 && ncomp != 3)) return false;
            if (payload_len < static_cast<size_t>(6 + ncomp * 3)) return false;
            hmax = vmax = 1;
            for (int i = 0; i < ncomp; ++i) {
                comps[i] = {};
                comps[i].id = seg[6 + i * 3];
                uint8_t hv = seg[6 + i * 3 + 1];
                comps[i].h = hv >> 4;
                comps[i].v = hv & 0x0F;
                comps[i].qid = seg[6 + i * 3 + 2];
                if (comps[i].h < 1 || comps[i].h > 4 || comps[i].v < 1 || comps[i].v > 4 || comps[i].qid >= 4)
                    return false;
                hmax = std::max(hmax, comps[i].h);
                vmax = std::max(vmax, comps[i].v);
            }
            got_sof = true;
        } else if (marker == 0xC2 || marker == 0xC1 || marker == 0xC3) {
            return false; // non-baseline JPEG unsupported
        } else if (marker == 0xDA) { // SOS
            if (!got_sof || payload_len < 1) return false;
            int ns = seg[0];
            if (ns != ncomp || payload_len < static_cast<size_t>(1 + ns * 2 + 3)) return false;
            int scan_order[3] = {};
            for (int i = 0; i < ns; ++i) {
                uint8_t cid = seg[1 + i * 2];
                uint8_t td_ta = seg[1 + i * 2 + 1];
                int ci = -1;
                for (int k = 0; k < ncomp; ++k) if (comps[k].id == cid) { ci = k; break; }
                if (ci < 0) return false;
                comps[ci].dc_id = td_ta >> 4;
                comps[ci].ac_id = td_ta & 0x0F;
                if (comps[ci].dc_id >= 4 || comps[ci].ac_id >= 4) return false;
                if (!dc_huff[comps[ci].dc_id].valid || !ac_huff[comps[ci].ac_id].valid) return false;
                if (!quant_valid[comps[ci].qid]) return false;
                scan_order[i] = ci;
            }
            if (seg[1 + ns * 2] != 0 || seg[1 + ns * 2 + 1] != 63 || seg[1 + ns * 2 + 2] != 0)
                return false;

            int mcu_w = hmax * 8;
            int mcu_h = vmax * 8;
            int mcu_cols = (w + mcu_w - 1) / mcu_w;
            int mcu_rows = (h + mcu_h - 1) / mcu_h;

            for (int i = 0; i < ncomp; ++i) {
                comps[i].plane_w = mcu_cols * comps[i].h * 8;
                comps[i].plane_h = mcu_rows * comps[i].v * 8;
                comps[i].plane.assign(static_cast<size_t>(comps[i].plane_w) * comps[i].plane_h, 128);
                comps[i].dc_pred = 0;
            }

            BitReader br{data + pos, data + size};
            int mcus_until_restart = restart_interval;
            int16_t block[64];

            for (int my = 0; my < mcu_rows; ++my) {
                for (int mx = 0; mx < mcu_cols; ++mx) {
                    for (int si = 0; si < ns; ++si) {
                        CompInfo& c = comps[scan_order[si]];
                        const HuffTable& dht = dc_huff[c.dc_id];
                        const HuffTable& aht = ac_huff[c.ac_id];
                        const uint16_t* q = quant[c.qid];
                        for (int bv = 0; bv < c.v; ++bv) {
                            for (int bh = 0; bh < c.h; ++bh) {
                                std::memset(block, 0, sizeof(block));
                                int s = br.decode_huff(dht);
                                if (s < 0 || s > 11) return false;
                                int diff = s ? extend_sign(br.get_bits(s), s) : 0;
                                c.dc_pred += diff;
                                block[0] = static_cast<int16_t>(c.dc_pred * q[0]);

                                for (int k = 1; k < 64;) {
                                    int rs = br.decode_huff(aht);
                                    if (rs < 0) return false;
                                    if (rs == 0) break; // EOB
                                    int r = rs >> 4;
                                    int sz = rs & 0x0F;
                                    if (sz == 0) {
                                        if (r == 15) { k += 16; continue; } // ZRL
                                        break;
                                    }
                                    k += r;
                                    if (k >= 64) return false;
                                    int v = extend_sign(br.get_bits(sz), sz);
                                    block[kZigZag[k]] = static_cast<int16_t>(v * q[k]);
                                    ++k;
                                }

                                int bx = (mx * c.h + bh) * 8;
                                int by = (my * c.v + bv) * 8;
                                idct_8x8(block, c.plane.data() + static_cast<size_t>(by) * c.plane_w + bx, c.plane_w);
                            }
                        }
                    }
                    if (restart_interval > 0 && --mcus_until_restart == 0) {
                        mcus_until_restart = restart_interval;
                        for (int i = 0; i < ncomp; ++i) comps[i].dc_pred = 0;
                        br.align_and_consume_restart();
                    }
                }
            }
            got_sos = true;
            break;
        }
    }

    if (!got_sof || !got_sos) return false;

    width = w;
    height = h;
    channels = ncomp;

    if (ncomp == 1) {
        out.resize(static_cast<size_t>(w) * h);
        const CompInfo& cy = comps[0];
        for (int y = 0; y < h; ++y)
            std::memcpy(out.data() + static_cast<size_t>(y) * w,
                        cy.plane.data() + static_cast<size_t>(y) * cy.plane_w, static_cast<size_t>(w));
        return true;
    }

    out.resize(static_cast<size_t>(w) * h * 3);
    const CompInfo& cy = comps[0];
    const CompInfo& cb = comps[1];
    const CompInfo& cr = comps[2];

    const bool is_420 = (cy.h == 2 && cy.v == 2 && cb.h == 1 && cb.v == 1 && cr.h == 1 && cr.v == 1);
    const bool is_444 = (cy.h == 1 && cy.v == 1 && cb.h == 1 && cb.v == 1 && cr.h == 1 && cr.v == 1);

    if (is_420) {
        // Libjpeg-style h2v2 fancy triangle upsampling ([9, 3, 3, 1] / 16 with edge clamp).
        const int cw = (w + 1) >> 1;
        const int ch = (h + 1) >> 1;
        auto sample_c = [&](const CompInfo& c, int cx, int cy_idx) -> int {
            cx = std::clamp(cx, 0, cw - 1);
            cy_idx = std::clamp(cy_idx, 0, ch - 1);
            return c.plane[static_cast<size_t>(cy_idx) * c.plane_w + cx];
        };
        for (int y = 0; y < h; ++y) {
            const uint8_t* yrow = cy.plane.data() + static_cast<size_t>(y) * cy.plane_w;
            uint8_t* dst = out.data() + static_cast<size_t>(y) * w * 3;
            int c_y0 = y >> 1;
            int c_y1 = (y & 1) ? (c_y0 + 1) : (c_y0 - 1);
            for (int x = 0; x < w; ++x) {
                int c_x0 = x >> 1;
                int c_x1 = (x & 1) ? (c_x0 + 1) : (c_x0 - 1);
                int cb_v = (9 * sample_c(cb, c_x0, c_y0) + 3 * sample_c(cb, c_x1, c_y0) +
                            3 * sample_c(cb, c_x0, c_y1) + sample_c(cb, c_x1, c_y1) + 8) >> 4;
                int cr_v = (9 * sample_c(cr, c_x0, c_y0) + 3 * sample_c(cr, c_x1, c_y0) +
                            3 * sample_c(cr, c_x0, c_y1) + sample_c(cr, c_x1, c_y1) + 8) >> 4;
                int Y = yrow[x];
                int Cb = cb_v - 128;
                int Cr = cr_v - 128;
                dst[x * 3 + 0] = clamp8(Y + ((91881 * Cr + 32768) >> 16));
                dst[x * 3 + 1] = clamp8(Y + ((-22554 * Cb - 46802 * Cr + 32768) >> 16));
                dst[x * 3 + 2] = clamp8(Y + ((116130 * Cb + 32768) >> 16));
            }
        }
        return true;
    }

    if (is_444) {
        for (int y = 0; y < h; ++y) {
            const uint8_t* yrow = cy.plane.data() + static_cast<size_t>(y) * cy.plane_w;
            const uint8_t* cbrow = cb.plane.data() + static_cast<size_t>(y) * cb.plane_w;
            const uint8_t* crrow = cr.plane.data() + static_cast<size_t>(y) * cr.plane_w;
            uint8_t* dst = out.data() + static_cast<size_t>(y) * w * 3;
            for (int x = 0; x < w; ++x) {
                int Y = yrow[x];
                int Cb = static_cast<int>(cbrow[x]) - 128;
                int Cr = static_cast<int>(crrow[x]) - 128;
                dst[x * 3 + 0] = clamp8(Y + ((91881 * Cr + 32768) >> 16));
                dst[x * 3 + 1] = clamp8(Y + ((-22554 * Cb - 46802 * Cr + 32768) >> 16));
                dst[x * 3 + 2] = clamp8(Y + ((116130 * Cb + 32768) >> 16));
            }
        }
        return true;
    }

    // Generic nearest-neighbor fallback for 4:2:2 or other valid baseline subsampling.
    for (int y = 0; y < h; ++y) {
        uint8_t* dst = out.data() + static_cast<size_t>(y) * w * 3;
        int yy = y * cy.v / vmax;
        int cby = y * cb.v / vmax;
        int cry = y * cr.v / vmax;
        for (int x = 0; x < w; ++x) {
            int Y = cy.plane[static_cast<size_t>(yy) * cy.plane_w + x * cy.h / hmax];
            int Cb = static_cast<int>(cb.plane[static_cast<size_t>(cby) * cb.plane_w + x * cb.h / hmax]) - 128;
            int Cr = static_cast<int>(cr.plane[static_cast<size_t>(cry) * cr.plane_w + x * cr.h / hmax]) - 128;
            dst[x * 3 + 0] = clamp8(Y + ((91881 * Cr + 32768) >> 16));
            dst[x * 3 + 1] = clamp8(Y + ((-22554 * Cb - 46802 * Cr + 32768) >> 16));
            dst[x * 3 + 2] = clamp8(Y + ((116130 * Cb + 32768) >> 16));
        }
    }
    return true;
}

std::unique_ptr<NmvFile> NmvFile::parse(std::vector<uint8_t> raw) {
    if (raw.size() < 19) return nullptr;
    const uint8_t* b = raw.data();
    size_t sz = raw.size();

    auto nmv = std::make_unique<NmvFile>();
    nmv->flag = rd_le16(b);
    size_t pos = 2;

    if (std::memcmp(b + pos, "GraF", 4) != 0) return nullptr;
    pos += 4;
    if (pos + 13 > sz) return nullptr;
    nmv->width = static_cast<int>(rd_le32(b + pos));
    nmv->height = static_cast<int>(rd_le32(b + pos + 4));
    nmv->bpp = b[pos + 8];
    uint32_t first_size = rd_le32(b + pos + 9);
    pos += 13;

    if (nmv->width <= 0 || nmv->height <= 0 || (nmv->bpp != 3 && nmv->bpp != 4)) return nullptr;
    if (pos + first_size > sz) return nullptr;
    nmv->frames.push_back({0, static_cast<uint32_t>(pos), first_size});
    pos += first_size;

    while (pos + 12 <= sz && std::memcmp(b + pos, "GraK", 4) == 0) {
        uint32_t t_ms = rd_le32(b + pos + 4);
        uint32_t f_sz = rd_le32(b + pos + 8);
        pos += 12;
        if (pos + f_sz > sz) return nullptr;
        nmv->frames.push_back({t_ms, static_cast<uint32_t>(pos), f_sz});
        pos += f_sz;
    }

    nmv->data = std::move(raw);
    return nmv;
}

uint32_t NmvFile::duration_ms() const {
    if (frames.size() <= 1) return 33;
    uint32_t last = frames.back().time_ms;
    uint32_t step = frames.size() >= 2 ? std::max<uint32_t>(1, last / static_cast<uint32_t>(frames.size() - 1)) : 33;
    return std::max<uint32_t>(1, last + step);
}

int NmvFile::frame_at(int64_t elapsed_ms, bool loop) const {
    if (frames.empty()) return -1;
    if (frames.size() == 1) return 0;
    if (elapsed_ms < 0) elapsed_ms = 0;
    uint32_t dur = duration_ms();
    int64_t t = loop ? (elapsed_ms % dur) : std::min<int64_t>(elapsed_ms, dur);
    auto it = std::upper_bound(frames.begin(), frames.end(), static_cast<uint32_t>(t),
                               [](uint32_t val, const NmvFrame& f) { return val < f.time_ms; });
    if (it == frames.begin()) return 0;
    return static_cast<int>(std::distance(frames.begin(), std::prev(it)));
}

bool NmvFile::decode_frame(int index, std::vector<uint8_t>& out_bgra) const {
    out_bgra.clear();
    if (index < 0 || index >= static_cast<int>(frames.size())) return false;
    const NmvFrame& f = frames[static_cast<size_t>(index)];
    if (static_cast<size_t>(f.offset) + f.size > data.size()) return false;
    const uint8_t* payload = data.data() + f.offset;
    const size_t payload_size = f.size;

    const int w = width;
    const int h = height;
    const size_t npix = static_cast<size_t>(w) * h;

    if (flag == 0) {
        // EXE 0x4c1ca0: zlib -> bottom-up DIB, horizontal byte Sub delta per row, NO RGB inversion.
        const size_t dib_stride = (static_cast<size_t>(w) * bpp + 3u) & ~size_t(3);
        const size_t expected = dib_stride * h;
        std::vector<uint8_t> dib = zlib_inflate_all(payload, payload_size, expected);
        if (dib.size() < expected) return false;
        const int step = bpp;
        for (int row = 0; row < h; ++row) {
            uint8_t* r = dib.data() + static_cast<size_t>(row) * dib_stride;
            for (int x = step; x < w * step; ++x)
                r[x] = static_cast<uint8_t>(r[x] + r[x - step]);
        }
        out_bgra.resize(npix * 4);
        for (int y = 0; y < h; ++y) {
            const uint8_t* src = dib.data() + static_cast<size_t>(h - 1 - y) * dib_stride;
            uint8_t* dst = out_bgra.data() + static_cast<size_t>(y) * w * 4;
            if (bpp == 4) {
                std::memcpy(dst, src, static_cast<size_t>(w) * 4);
            } else {
                for (int x = 0; x < w; ++x) {
                    dst[x * 4 + 0] = src[x * 3 + 0];
                    dst[x * 4 + 1] = src[x * 3 + 1];
                    dst[x * 4 + 2] = src[x * 3 + 2];
                    dst[x * 4 + 3] = 255;
                }
            }
        }
        return true;
    }

    if (flag == 3) {
        // EXE 0x4c2c50: zlib -> (bpp==4: bottom-up Sub alpha + top-down 3-ch JPEG; bpp==3: top-down 3-ch JPEG).
        // EXE 0x456d53: libjpeg JCS_RGB bytes [R_jpg, G_jpg, B_jpg] written directly into Windows BGR DIB [B, G, R].
        std::vector<uint8_t> buf = zlib_inflate_all(payload, payload_size, (bpp == 4 ? npix : 0) + payload_size * 2);
        if (buf.empty()) return false;
        const size_t alpha_bytes = (bpp == 4) ? npix : 0;
        if (buf.size() <= alpha_bytes) return false;

        int jw = 0, jh = 0, jc = 0;
        std::vector<uint8_t> rgb;
        if (!decode_baseline_jpeg(buf.data() + alpha_bytes, buf.size() - alpha_bytes, jw, jh, jc, rgb))
            return false;
        if (jw != w || jh != h || jc != 3) return false;

        out_bgra.resize(npix * 4);
        if (bpp == 3) {
            for (size_t i = 0; i < npix; ++i) {
                out_bgra[i * 4 + 0] = rgb[i * 3 + 0]; // B = R_jpg (EXE 0x456d53)
                out_bgra[i * 4 + 1] = rgb[i * 3 + 1]; // G = G_jpg
                out_bgra[i * 4 + 2] = rgb[i * 3 + 2]; // R = B_jpg
                out_bgra[i * 4 + 3] = 255;
            }
        } else {
            for (int y = 0; y < h; ++y) {
                const uint8_t* arow = buf.data() + static_cast<size_t>(h - 1 - y) * w;
                const uint8_t* crow = rgb.data() + static_cast<size_t>(y) * w * 3;
                uint8_t* dst = out_bgra.data() + static_cast<size_t>(y) * w * 4;
                uint8_t acc = 0;
                for (int x = 0; x < w; ++x) {
                    acc = static_cast<uint8_t>(acc + arow[x]);
                    dst[x * 4 + 0] = crow[x * 3 + 0]; // B = R_jpg
                    dst[x * 4 + 1] = crow[x * 3 + 1]; // G = G_jpg
                    dst[x * 4 + 2] = crow[x * 3 + 2]; // R = B_jpg
                    dst[x * 4 + 3] = acc;
                }
            }
        }
        return true;
    }

    if (flag == 4) {
        // EXE 0x4c27e0: uncompressed -> (bpp==4: u32 alpha_len + 1-ch alpha JPEG + 3-ch color JPEG;
        //                                bpp==3: 3-ch color JPEG). Both top-down.
        if (bpp == 3) {
            int jw = 0, jh = 0, jc = 0;
            std::vector<uint8_t> rgb;
            if (!decode_baseline_jpeg(payload, payload_size, jw, jh, jc, rgb)) return false;
            if (jw != w || jh != h || jc != 3) return false;
            out_bgra.resize(npix * 4);
            for (size_t i = 0; i < npix; ++i) {
                out_bgra[i * 4 + 0] = rgb[i * 3 + 0];
                out_bgra[i * 4 + 1] = rgb[i * 3 + 1];
                out_bgra[i * 4 + 2] = rgb[i * 3 + 2];
                out_bgra[i * 4 + 3] = 255;
            }
            return true;
        }
        if (payload_size < 4) return false;
        uint32_t alpha_len = rd_le32(payload);
        if (4u + static_cast<size_t>(alpha_len) >= payload_size) return false;

        int aw = 0, ah = 0, ac = 0;
        std::vector<uint8_t> alpha;
        if (!decode_baseline_jpeg(payload + 4, alpha_len, aw, ah, ac, alpha)) return false;
        if (aw != w || ah != h || ac != 1) return false;

        int cw = 0, ch = 0, cc = 0;
        std::vector<uint8_t> rgb;
        if (!decode_baseline_jpeg(payload + 4 + alpha_len, payload_size - 4 - alpha_len, cw, ch, cc, rgb))
            return false;
        if (cw != w || ch != h || cc != 3) return false;

        out_bgra.resize(npix * 4);
        for (size_t i = 0; i < npix; ++i) {
            out_bgra[i * 4 + 0] = rgb[i * 3 + 0]; // B = R_jpg (EXE 0x456d53)
            out_bgra[i * 4 + 1] = rgb[i * 3 + 1]; // G = G_jpg
            out_bgra[i * 4 + 2] = rgb[i * 3 + 2]; // R = B_jpg
            out_bgra[i * 4 + 3] = alpha[i];
        }
        return true;
    }

    return false;
}

} // namespace nexas
