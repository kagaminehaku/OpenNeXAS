#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace nexas {

// Shift-JIS (CP932) as used by the game files → UTF-8. Unmapped bytes become U+FFFD.
std::string sjis_to_utf8(std::string_view sjis);

// UTF-8 ↔ UTF-32 (the engine keeps message text as code points so that per-character
// data lines up with the UI's characters; game text is all in the BMP).
std::u32string utf8_to_utf32(std::string_view utf8);
std::string utf32_to_utf8(std::u32string_view text);
void append_utf8(std::string& out, char32_t c);

} // namespace nexas
