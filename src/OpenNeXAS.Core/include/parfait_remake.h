#pragma once

#include "formats.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>

namespace nexas {

// Parfait Remake (GIGA 2021, id "PARFAITREMAKE"). Its engine is Majikoi A's some years on: the same script files and
// opcodes (two more), the same interface classes, 476 builtins instead of 451 and 947 System.dat columns instead of 707.
// Its scripts and tables are turned into Majikoi A's as they are read, so what plays Majikoi A plays it too.
// GameProfile::is_parfait_remake says when. The addresses here and in script_vm_parfait_remake.cpp are those of the
// game's program of 2021-02-17 (builtin dispatcher 0x5c495d, table 0x5cece0; script interpreter 0x749d5c, table 0x74ad68).

bool is_parfait_remake_table(const DatTable& system);

// Seven more games have this engine a little older or newer (giga_games.cpp). What is read of them is first turned into
// Parfait Remake's, so everything after that is the same. A game's number is GameProfile::giga_game(), 0 = Parfait Remake.
constexpr int kParfaitRemakeColumns = 947, kParfaitRemakeRows = 494; // of System.dat, Button.dat
int find_giga_game(const DatTable& system); // -1: none of them
std::unique_ptr<DatTable> giga_columns(const DatTable& system, int game); // null: nothing to turn
std::unique_ptr<DatTable> giga_buttons(const DatTable& buttons, int game);
bool giga_one_interface(int game); // its interface is one Interface.spm still, as Majikoi A's
constexpr uint32_t kGigaOwn = 0x400; // a builtin Parfait Remake does not have: this + its id in Aquarium, the newest
uint32_t giga_builtin(uint32_t id, int game);
// System.dat with Majikoi A's 707 columns, and Button.dat with its 465 rows; what the game's own table holds follows
// from there on, for the screens that are this game's own.
constexpr int kParfaitRemakeSystemColumns = 707, kParfaitRemakeButtonRows = 465;
std::unique_ptr<DatTable> parfait_remake_columns(const DatTable& system, bool one_interface);
// Any table of Config.pac (its name in lower case) as Majikoi A has it.
std::unique_ptr<DatTable> parfait_remake_table(const std::string& name, std::unique_ptr<DatTable> table, int game);

// Save files: 1-120 the player's, then 24 autosaves and 12 quick saves, the newest first.
constexpr int kParfaitRemakeFirstAutosave = 201, kParfaitRemakeFirstQuickSave = 301;

// Settings Majikoi A has no row for: this + their row in Button.dat. Among them what a key does, 82 of them from row 327
// on (KeyCommand.dat has the defaults); then each voice's volume, and who speaks the system voice (-2 = anyone).
constexpr int kParfaitRemakeSettings = 5000, kParfaitRemakeFirstKey = kParfaitRemakeSettings + 327, kParfaitRemakeKeys = 82;
constexpr int kParfaitRemakeVoiceVolumes = 5500, kParfaitRemakeSystemVoice = 5600;

// A builtin id as Majikoi A's, or kParfaitRemakeBase + id for one Majikoi A's VM does not have
// (ScriptVm::call_builtin_parfait_remake).
constexpr uint32_t kParfaitRemakeBase = 0x400;
uint32_t parfait_remake_builtin(uint32_t id);
bool parfait_remake_draws(uint32_t a_id); // whether it (Majikoi A's id) is about pictures, stands, objects: what a plane has of its own

// Majikoi A keeps all pictures of the interface in Interface.spm. Here each part has a file of its own with the same
// animations under the same names, numbered from 0. This puts them back into one: file n's from n x 300 on.
std::unique_ptr<SpmFile> parfait_remake_interface(const std::function<std::unique_ptr<SpmFile>(const std::string&)>& load,
                                                  bool one_interface);

} // namespace nexas
