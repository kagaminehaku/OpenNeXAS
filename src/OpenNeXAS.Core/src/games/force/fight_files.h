// The files of BALDR FORCE's fights: sprites (.spr), attacks (.waz, Tama.dat), minds (.cpu), maps (.map), and the table of its machines.
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace nexas::force {

using Bytes = std::vector<uint8_t>;

// A row of a file, read by the places of its fields; they are given where they are used.
class Row {
public:
    Row() = default;
    explicit Row(const uint8_t* at) : at_(at) {}
    explicit operator bool() const { return at_ != nullptr; }
    int s8(int o) const { return static_cast<int8_t>(at_[o]); }
    int u8(int o) const { return at_[o]; }
    int s16(int o) const { return static_cast<int16_t>(at_[o] | at_[o + 1] << 8); }
    int s32(int o) const {
        return static_cast<int32_t>(at_[o] | at_[o + 1] << 8 | at_[o + 2] << 16 | static_cast<uint32_t>(at_[o + 3]) << 24);
    }
    Row at(int o) const { return Row(at_ + o); }
    bool operator==(const Row& r) const { return at_ == r.at_; }

private:
    const uint8_t* at_ = nullptr;
};

// .spr (0x4126d0): the frames of a machine, the effects or the things on a map.
struct SpriteFile {
    static constexpr int Boxes = 32, Animations = 512;
    struct Box {
        int left = 0, top = 0, right = 0, bottom = 0;
        bool empty() const { return left == right || top == bottom; }
    };
    struct Piece {
        int picture;
        Box to, from;
        int blit;
    };
    struct Frame {
        int blit = 0;
        std::vector<Piece> pieces;
        std::array<Box, Boxes> boxes; // 0 the feet, 2 its body, 4 its height, 5.. the rest by the attacks
    };
    struct Show {
        int frame, time;
    };
    std::vector<std::string> pictures;
    std::vector<Frame> frames;
    std::array<std::vector<Show>, Animations> animations;

    static std::optional<SpriteFile> read(const Bytes& data);
};

// .waz: what a machine attacks with; Tama.dat: what flies. A block is what an attack does for a while, a step a part of it.
struct AttackFile {
    static constexpr int StepSize = 48;
    struct Block {
        Row row;
        std::vector<Row> steps;
    };
    struct Attack {
        Row row;
        std::string name; // Shift-JIS
        std::vector<Block> blocks;
    };
    Bytes data;
    std::vector<Attack> attacks;

    AttackFile() = default;
    AttackFile(AttackFile&&) = default; // the rows point into the data
    AttackFile& operator=(AttackFile&&) = default;
    static std::optional<AttackFile> read(Bytes data);
};

// .cpu (0x4549b0).
struct MindFile {
    struct Combo {
        int near;               // which way it is chosen
        std::vector<Row> steps; // 48 bytes each
    };
    Bytes data;
    Row head;
    std::vector<Row> moves;  // 96 bytes each
    std::vector<Combo> combos;
    std::vector<Row> guards; // 24 bytes each

    MindFile() = default;
    MindFile(MindFile&&) = default;
    MindFile& operator=(MindFile&&) = default;
    static std::optional<MindFile> read(Bytes data);
};

// .map (0x4201b0).
struct MapFile {
    static constexpr int Cell = 16;
    enum Wall : uint8_t { Ground = 1, Air = 2, Shots = 4 };
    struct Thing {
        int animation, x, y;
        int number; // as the file counts them
    };
    struct Area {
        int left, top, right, bottom;
    };
    std::string ground, things_file; // Shift-JIS, without what follows the point
    int width = 0, height = 0;       // pixels
    int columns = 0, rows = 0;
    std::vector<uint16_t> tiles; // of the picture of the ground
    std::vector<uint8_t> walls, floor;
    std::vector<Thing> things; // by their y
    std::array<Area, 8> areas{};
    std::array<std::pair<int, int>, 16> gates{}; // where enemies come, -999 = none

    static std::optional<MapFile> read(const Bytes& data);
    uint8_t wall(int column, int row) const {
        return column < 0 || row < 0 || column >= columns || row >= rows ? 0 : walls[static_cast<size_t>(row) * columns + column];
    }
    uint8_t floor_at(int x, int y) const {
        const int c = x / Cell, r = y / Cell;
        return x < 0 || y < 0 || c >= columns || r >= rows ? 0 : floor[static_cast<size_t>(r) * columns + c];
    }
};

// The program's own table (0x4cacac).
// The letters over the fights (Dat/Fnt10x10.fnt): one bit a point.
struct NetFont {
    int width = 0, height = 0; // of a letter of two bytes
    Bytes glyphs;
    static std::optional<NetFont> read(const Bytes& data); // 0x414ed0
    // A .png of one row with an edge of a point around it; from one colour at the top to another.
    std::vector<uint8_t> draw(const std::string& text, uint32_t top, uint32_t bottom, uint32_t edge) const;
};

struct MachineInfo {
    const char* file;
    uint8_t size;    // 1: its end is a big one
    uint16_t worth;  // of the score
    uint8_t flies;   // how high it hangs
    bool small;      // a virus: half the life, another end
};
inline constexpr int Machines = 80;
const MachineInfo& machine_info(int character);

} // namespace nexas::force
