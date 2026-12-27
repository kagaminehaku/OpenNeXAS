#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace nexas {

// Shift-JIS (CP932) as used by the game files → UTF-8. Unmapped bytes become U+FFFD.
std::string sjis_to_utf8(std::string_view sjis);

// Newer games write UTF-8 (Aquarium, 2023). A file's strings are all one or the other: feed them all, then ask.
class TextEncoding {
public:
    void add(std::string_view text);
    bool utf8() const { return valid_ && long_ > 0; }
    std::string decode(std::string_view text) const { return utf8() ? std::string(text) : sjis_to_utf8(text); }

private:
    bool valid_ = true;
    int long_ = 0; // characters of three bytes
};

// UTF-8 ↔ UTF-32 (the engine keeps message text as code points so that per-character
// data lines up with the UI's characters; game text is all in the BMP).
std::u32string utf8_to_utf32(std::string_view utf8);
std::string utf32_to_utf8(std::u32string_view text);
void append_utf8(std::string& out, char32_t c);

} // namespace nexas
