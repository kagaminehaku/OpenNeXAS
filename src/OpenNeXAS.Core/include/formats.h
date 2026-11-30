#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <variant>
#include <vector>

namespace nexas {

// Config.pac *.dat table: u32 column count, u32 column type per column
// (1 = NUL-terminated Shift-JIS string, 2 = int32), then rows to the end of the file.
// Strings are converted to UTF-8.
class DatTable {
public:
    static std::unique_ptr<DatTable> parse(const uint8_t* data, size_t size);

    int count() const { return static_cast<int>(rows_.size()); }
    int columns() const { return columns_; }
    bool is_string(int col) const { return col >= 0 && col < columns_ && types_[col] == 1; }
    int32_t get_int(int row, int col) const;
    const std::string& get_str(int row, int col) const;

private:
    using Cell = std::variant<int32_t, std::string>;
    int columns_ = 0;
    std::vector<int> types_;
    std::vector<std::vector<Cell>> rows_;
};

// One image piece of an SPM frame: source rectangle of an image drawn at a destination rectangle.
struct SpmPart {
    int image;
    int dest_left, dest_top, dest_right, dest_bottom;
    int src_left, src_top, src_right, src_bottom;
};

struct SpmFrame {
    int left, top, right, bottom;
    std::vector<SpmPart> parts;
};

// "SPM VER-2.00" sprite file:
//   "SPM VER-2.00\0", u32 frame count, frames, u32 image count, NUL-terminated image names, (animation tables).
// Frame: u32 part count, u32 w, u32 h, i32 left, top, right, bottom, 3 × u32 reserved,
//        u32 extra count, an extra block of varying size, then parts.
// Part:  u32 image, i32 dest left, top, right, bottom, u32 w, h, src left, top, right, bottom, 3 × u32.
// Coordinates are relative to the sprite's origin (e.g. a stand's feet).
class SpmFile {
public:
    static std::unique_ptr<SpmFile> parse(const uint8_t* data, size_t size);

    std::vector<SpmFrame> frames;
    std::vector<std::string> images; // UTF-8 file names
};

} // namespace nexas
