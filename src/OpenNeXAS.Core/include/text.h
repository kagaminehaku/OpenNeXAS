#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace nexas {

// Shift-JIS (CP932) as used by the game files → UTF-8. Unmapped bytes become U+FFFD.
std::string sjis_to_utf8(std::string_view sjis);
std::string gbk_to_utf8(std::string_view gbk);

// Newer games write UTF-8 (Aquarium, 2023), Chinese translations GBK. A file's strings are all of one kind: feed them all,
// then ask. GBK read as Shift-JIS is mostly half-width katakana and bytes that mean nothing; a string of such a file with
// neither is Shift-JIS still.
class TextEncoding {
public:
    explicit TextEncoding(bool may_be_utf8 = true) : valid_(may_be_utf8) {}
    void add(std::string_view text);
    bool utf8() const { return valid_ && long_ > 0; }
    bool gbk() const { return gbk_ && wide_ >= 4 && odd_ * 2 > wide_; }
    std::string decode(std::string_view text) const;

private:
    bool valid_, gbk_ = true;
    int long_ = 0; // characters of three bytes
    int wide_ = 0, odd_ = 0; // characters past ASCII as Shift-JIS, and those of them that are odd in a text
};

// UTF-8 ↔ UTF-32 (the engine keeps message text as code points so that per-character
// data lines up with the UI's characters; game text is all in the BMP).
std::u32string utf8_to_utf32(std::string_view utf8);
std::string utf32_to_utf8(std::u32string_view text);
void append_utf8(std::string& out, char32_t c);

} // namespace nexas
