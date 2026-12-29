#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace nexas {

// Whose battle files they are. Dive2 (2009) and DiveX (2010) put things in between; what is read is always in Dive1's order,
// with what is new behind it.
enum class BaldrFormat { Dive1, Dive2, DiveX };

// The attacks of BALDR SKY's battles (.waz; addresses are Dive1's of 2009). An attack is a list of blocks, a block has
// 67 slots (names at 0x786d00: the picture, the zoom, the direction ... the hits, the bullets, the sounds, the jump to
// another block), and a slot is a list of events, each with the frames it lasts.
enum WazSlotNumber {
    kWazSprite = 0, kWazZoom = 1, kWazZoomX = 2, kWazZoomY = 3, kWazZoomYSlow = 4, kWazZoomBase = 5, kWazShake = 6,
    kWazAttribute = 7, kWazDirection = 8, kWazDirectionAdd = 9, kWazTurn = 10, kWazPosition = 11, kWazPositionFree = 12,
    kWazVectorDirection = 15, kWazVectorAdd = 16, kWazVectorTurn = 17, kWazSpeed = 18, kWazRise = 19, kWazGravityAdd = 20,
    kWazFloor = 21, kWazInertia = 22, kWazMoveRate = 23, kWazAttackRate = 24, kWazKnockRate = 25, kWazGravityRate = 26,
    kWazRiseRate = 27, kWazFloatRate = 28, kWazSearchRate = 29, kWazFrictionRate = 30, kWazPushRate = 31, kWazHitMelee = 39,
    kWazHitBullet = 40, kWazCancel = 44, kWazEffect = 45, kWazSound = 49, kWazVoice = 50, kWazShadow = 51, kWazDepth = 52,
    kWazCounter = 34, kWazArmour = 35, kWazInvincible = 36, kWazCharge = 47, kWazTouch = 48, kWazSlow = 64, kWazSlowRate = 65, kWazChange = 66,
    // Dive2 (0x762df0) and DiveX (0x85e558).
    kWazHeight = 67, kWazHitDirection = 68, kWazArmourStop = 69, kWazStatus = 70, kWazRadial = 71, kWazSlots = 72
};

// Where the numbers of an event of slot 70, or of the last part of a hit, are: 15 numbers of a mech (DiveX 0x6412a0), then these.
enum WazStateNumber { kStateWhom = 15, kStateAgain = 16, kStateEnds = 17, kStateFrames = 18, kStateHow = 19, kStateThere = 24 };
inline constexpr size_t kHitState = 36;

// Whom a direction, a place or a condition is about (the rows OBJECTPOS of Dive2's Term.grp, and one more).
enum BaldrWhom {
    kWhomSelf = 0, kWhomTarget = 1, kWhomParent = 2, kWhomMech = 3, kWhomFriend = 4, kWhomFriendSame = 5, kWhomFriendOther = 6,
    kWhomEnemy = 7, kWhomScript = 8, kWhomLastHit = 9, kWhomAttacker = 10, kWhomTouched = 11, kWhomParentTarget = 12, kWhomFired = 13,
    kWhomView = 14, kWhomGoal = 15, kWhomBeam = 16, kWhomBeamFirst = 17, kWhomBeamLast = 18, kWhomLastShot = 19, kWhomKeptTo = 22
};

// What a direction, a place or a condition is measured from (0x57ba40 .. 0x57d0b0): value [i] is the exe's object + 4 + 4 i.
struct WazTerm {
    std::array<int32_t, 13> v{};
    int kind() const { return v[1]; }
};

struct WazEvent {
    int start = 0, end = 0; // frames, both included
    int type = 0;           // what follows (0x501260)
    std::vector<int32_t> values;
    std::vector<WazTerm> terms;
    std::vector<std::unique_ptr<WazEvent>> parts; // null where the file has none
    std::vector<std::vector<int32_t>> rows;
};

struct WazLoop { // at `end` the slot goes back to `start`, `count` times (-1: always)
    int start = 0, end = 0, count = 0;
};

struct WazSlot {
    std::vector<WazEvent> events;
    std::vector<WazLoop> loops;
};

struct WazBlock {
    std::array<WazSlot, kWazSlots> slots;
};

struct WazAttack {
    bool present = false;
    std::string name, id; // UTF-8
    std::vector<WazBlock> blocks;
    // The order they are played in: {block, 0}, or {entry to go back to, how often}.
    std::vector<std::array<int32_t, 2>> order;
};

struct WazFile {
    std::vector<WazAttack> attacks;
    static std::unique_ptr<WazFile> parse(const uint8_t* data, size_t size, BaldrFormat format = BaldrFormat::Dive1); // null when anything does not fit
};

// A mech (.mek): its names and numbers, the attacks of its motions, its weapons.
struct BaldrMech {
    std::array<std::string, 5> texts; // UTF-8: the mech, its English name, the pilot, theirs, a description
    std::array<int32_t, 22> numbers{}; // 19: how high it hovers, 20: its guard (Dive2 and DiveX), 21 is not known
    int attacks() const { return numbers[0]; } // row in WazaGroup.grp
    int sprite() const { return numbers[1]; }  // row in SpriteGroup.grp
    std::array<std::array<int32_t, 2>, 28> motions{}; // {row in MekaGroup.grp or -1, attack or -1}
    struct Weapon {
        bool present = false;
        std::array<std::string, 3> texts;
        std::array<int32_t, 19> numbers{};
    };
    std::vector<Weapon> weapons;
    // What the computer may do with it (0x573d50, 0x574ac0): the numbers in the file's order, kNoLimit for none.
    struct Thought {
        int kind = 0;                     // 1 moves, 2 attacks
        WazTerm when;
        std::array<int32_t, 5> chance{};  // priority (the least first), from which level, of 10000 each frame, as an answer, % when it is nobody's target
        std::array<int32_t, 21> limits{}; // from / to: distance, height, facing, hp %, heat %, heat left; frames at most; ends: far, near, height, angle; states
        int sees = 0, ends_sees = 0, answers = 0;
        std::array<int32_t, 2> ends{};    // states of its own and of the target's
        std::array<int32_t, 12> what{};   // a move; an attack: the weapon
    };
    struct Mind {
        std::string name;
        std::vector<Thought> thoughts;
    };
    std::vector<Mind> minds;
    static std::unique_ptr<BaldrMech> parse(const uint8_t* data, size_t size, BaldrFormat format = BaldrFormat::Dive1);
};

// A list of the battle's files (WazaGroup.grp, MekaGroup.grp, SpriteGroup.grp): rows of `strings` texts and `numbers`
// numbers, some rows empty.
using BaldrGroup = std::vector<std::optional<std::vector<std::string>>>;
std::optional<BaldrGroup> read_baldr_group(const uint8_t* data, size_t size, int strings, int numbers);
// SeGroup.grp: the files of its sounds, by group and number.
std::vector<std::vector<std::string>> read_baldr_sounds(const uint8_t* data, size_t size);

} // namespace nexas
