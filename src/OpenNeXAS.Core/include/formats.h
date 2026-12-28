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
    enum class FixedKind { Int32, SjisFixed, ConstInt };
    struct FixedField {
        FixedKind kind = FixedKind::Int32;
        size_t offset = 0;
        size_t size = 4; // bytes for SjisFixed; unused for Int32
        int32_t const_value = 0;
    };

    static std::unique_ptr<DatTable> parse(const uint8_t* data, size_t size);
    // Fixed-size binary record table (Aozora / Parfait *.dat) mapped into DatTable columns.
    static std::unique_ptr<DatTable> parse_fixed(const uint8_t* data, size_t size, size_t record_size,
                                                 const std::vector<FixedField>& fields);

    // The same rows with other columns: from[i] is the column that becomes column i, NoNumber / NoString an empty one.
    static constexpr int NoNumber = -1, NoString = -2;
    std::unique_ptr<DatTable> with_columns(const std::vector<int>& from) const;
    // The same columns with other rows: from[i] is the row that becomes row i (-1: an empty one).
    std::unique_ptr<DatTable> with_rows(const std::vector<int>& from) const;

    int count() const { return static_cast<int>(rows_.size()); }
    int columns() const { return columns_; }
    bool is_string(int col) const { return col >= 0 && col < columns_ && types_[col] == 1; }
    int32_t get_int(int row, int col) const;
    const std::string& get_str(int row, int col) const;
    void set_int(int row, int col, int32_t value); // a number's cell only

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
    // The part's blit flag (+0x2c; bits 0x30000000 flip it) and alpha (+0x30, 256 = as drawn):
    // CAnime's draw (0x52a330 / 0x52d510) uses them when the owner gives no blit of its own,
    // the alpha as part alpha × owner alpha >> 8.
    int flag = 0, alpha = 256;
};

struct SpmBox { // one of a frame's up to 32 boxes: what can be hit, how tall it is, where shots leave
    int number, kind, left, top, right, bottom, low, tall; // low: above the ground
};

struct SpmFrame {
    int left, top, right, bottom;
    bool has_hit = false;
    int hit_left = 0, hit_top = 0, hit_right = 0, hit_bottom = 0;
    std::vector<SpmPart> parts;
    std::vector<SpmBox> boxes;
};

// A named frame sequence from an SPM's animation table. The exe steps one a frame (60 a second,
// 0x529c80): each step shows its frame for duration + 1 frames (0x529b40 sums them); a looping
// animation wraps around the total, another stays on its last frame.
struct SpmAnimation {
    struct Step { int duration, frame; };
    std::string name; // UTF-8
    std::vector<Step> steps;
    // How many directions a step has pictures for (index into 1, 2, 4, 8, 16, 24, 40, and 7: any, turned), and which of them
    // are others mirrored: 0 none, 1 left and right, 2 up and down too (BALDR SKY Dive1 0x6d5530).
    int directions = 0, mirror = 0;

    int total_frames() const;
    // The frame shown `ticks` frames in, or -1 for an empty animation.
    int frame_at(int64_t ticks, bool loop) const;
};

// "SPM VER-2.00" sprite file (2.02 adds two bytes, see SpmFile::parse):
//   "SPM VER-2.00\0", u32 frame count, frames, u32 image count, NUL-terminated image names,
//   animation table: u32 page count (1), u32 count, per animation a NUL-terminated cp932 name,
//   u32 step count, 2 x i32 (0 in マジこい！), steps of i32 duration, i32 frame × pages. Interface.spm
//   stores the table twice, identical; the first is read.
// Frame: u32 part count, u32 w, u32 h, i32 left, top, right, bottom, 3 × u32 reserved,
//        u32 extra count, an extra block of varying size, then parts.
// Part:  u32 image, i32 dest left, top, right, bottom, u32 w, h, src left, top, right, bottom, 3 × u32.
// Coordinates are relative to the sprite's origin (e.g. a stand's feet).
class SpmFile {
public:
    // Parses both "SPM VER-2.00" (Majikoi) and "ANI\0" (Aozora / Parfait) sprite files.
    static std::unique_ptr<SpmFile> parse(const uint8_t* data, size_t size);
    // "SPC VER-1.00": the animation table of a "SPM VER-1.00" file, which holds only frames.
    void read_spc(const uint8_t* data, size_t size);

    bool version_1 = false; // "SPM VER-1.00" (Fossette): a .bmp in it is cut out by its .fil, or by its black
    bool is_ani = false; // true when parsed from "ANI\0" (layer.frame indexes animations, not frames)
    std::vector<SpmFrame> frames;
    std::vector<std::string> images; // UTF-8 file names
    std::vector<SpmAnimation> animations;
};

} // namespace nexas
