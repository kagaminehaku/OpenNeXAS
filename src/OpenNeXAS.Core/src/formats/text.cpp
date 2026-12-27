#include "text.h"

namespace nexas {

#include "sjis_table.inc"
#include "gbk_table.inc"

void append_utf8(std::string& out, char32_t c) {
    if (c < 0x80) {
        out += static_cast<char>(c);
    } else if (c < 0x800) {
        out += static_cast<char>(0xC0 | (c >> 6));
        out += static_cast<char>(0x80 | (c & 0x3F));
    } else if (c < 0x10000) {
        out += static_cast<char>(0xE0 | (c >> 12));
        out += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (c & 0x3F));
    } else {
        out += static_cast<char>(0xF0 | (c >> 18));
        out += static_cast<char>(0x80 | ((c >> 12) & 0x3F));
        out += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (c & 0x3F));
    }
}

static int lead_index(uint8_t b) {
    if (b >= 0x81 && b <= 0x9F) return b - 0x81;
    if (b >= 0xE0 && b <= 0xFC) return b - 0xE0 + 31;
    return -1;
}

std::string sjis_to_utf8(std::string_view sjis) {
    std::string out;
    out.reserve(sjis.size() * 3 / 2);
    for (size_t i = 0; i < sjis.size(); ++i) {
        uint8_t b = static_cast<uint8_t>(sjis[i]);
        if (b < 0x80) {
            out += static_cast<char>(b);
            continue;
        }
        if (b >= 0xA1 && b <= 0xDF) { // half-width katakana
            append_utf8(out, 0xFF61 + (b - 0xA1));
            continue;
        }
        int lead = lead_index(b);
        if (lead >= 0 && i + 1 < sjis.size()) {
            uint8_t t = static_cast<uint8_t>(sjis[i + 1]);
            if (t >= 0x40 && t <= 0xFC) {
                uint16_t c = kSjisTable[lead][t - 0x40];
                append_utf8(out, c ? c : 0xFFFD);
                ++i;
                continue;
            }
        }
        append_utf8(out, 0xFFFD);
    }
    return out;
}

static std::string gbk_to_utf8(std::string_view gbk) {
    std::string out;
    out.reserve(gbk.size() * 3 / 2);
    for (size_t i = 0; i < gbk.size(); ++i) {
        const uint8_t b = static_cast<uint8_t>(gbk[i]);
        const uint8_t t = i + 1 < gbk.size() ? static_cast<uint8_t>(gbk[i + 1]) : 0;
        if (b < 0x80) out += static_cast<char>(b);
        else if (b == 0x80 || b == 0xFF || t < 0x40 || t == 0xFF) append_utf8(out, 0xFFFD);
        else {
            const uint16_t c = kGbkTable[b - 0x81][t - 0x40];
            append_utf8(out, c ? c : 0xFFFD);
            ++i;
        }
    }
    return out;
}

std::string TextEncoding::decode(std::string_view text) const {
    if (utf8()) return std::string(text);
    if (gbk()) { // the names of files stay as they were
        TextEncoding one(false);
        one.add(text);
        if (one.odd_ != 0) return gbk_to_utf8(text);
    }
    return sjis_to_utf8(text);
}

void TextEncoding::add(std::string_view s) {
    for (size_t i = 0; i < s.size(); ++i) { // as Shift-JIS
        const uint8_t b = static_cast<uint8_t>(s[i]);
        if (b < 0x80) continue;
        ++wide_;
        const int lead = lead_index(b);
        const uint8_t t = i + 1 < s.size() ? static_cast<uint8_t>(s[i + 1]) : 0;
        if (lead >= 0 && t >= 0x40 && t <= 0xFC && kSjisTable[lead][t - 0x40]) ++i;
        else ++odd_;
    }
    for (size_t i = 0; gbk_ && i < s.size(); ++i) {
        const uint8_t b = static_cast<uint8_t>(s[i]);
        if (b < 0x80) continue;
        const uint8_t t = ++i < s.size() ? static_cast<uint8_t>(s[i]) : 0;
        gbk_ = b > 0x80 && b < 0xFF && t >= 0x40 && t < 0xFF && kGbkTable[b - 0x81][t - 0x40];
    }
    for (size_t i = 0; valid_ && i < s.size();) {
        const uint8_t b = static_cast<uint8_t>(s[i++]);
        if (b < 0x80) continue;
        const int extra = b >= 0xC2 && b <= 0xDF ? 1 : (b & 0xF0) == 0xE0 ? 2 : b >= 0xF0 && b <= 0xF4 ? 3 : 0;
        valid_ = extra != 0 && i + extra <= s.size();
        for (int k = 0; valid_ && k < extra; ++k) valid_ = (static_cast<uint8_t>(s[i++]) & 0xC0) == 0x80;
        long_ += valid_ && extra == 2;
    }
}

std::u32string utf8_to_utf32(std::string_view s) {
    std::u32string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size();) {
        uint8_t b = static_cast<uint8_t>(s[i]);
        char32_t c;
        int extra;
        if (b < 0x80) { c = b; extra = 0; }
        else if ((b & 0xE0) == 0xC0) { c = b & 0x1F; extra = 1; }
        else if ((b & 0xF0) == 0xE0) { c = b & 0x0F; extra = 2; }
        else if ((b & 0xF8) == 0xF0) { c = b & 0x07; extra = 3; }
        else { out += U'�'; ++i; continue; }
        if (i + extra >= s.size()) { // truncated sequence at the end
            out += U'�';
            break;
        }
        for (int k = 1; k <= extra; ++k) c = (c << 6) | (static_cast<uint8_t>(s[i + k]) & 0x3F);
        out += c;
        i += extra + 1;
    }
    return out;
}

std::string utf32_to_utf8(std::u32string_view text) {
    std::string out;
    out.reserve(text.size() * 3);
    for (char32_t c : text) append_utf8(out, c);
    return out;
}

} // namespace nexas
