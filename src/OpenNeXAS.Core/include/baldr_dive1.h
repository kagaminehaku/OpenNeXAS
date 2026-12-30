#pragma once

#include "formats.h"
#include "script.h"

#include <cstdint>
#include <filesystem>
#include <memory>

namespace nexas {

// The builtins only the editions of 2009 have a case for so far (ScriptVm::call_builtin_baldr_2009).
constexpr uint32_t kBaldr2009Builtins[] = {0x002, 0x195, 0x196, 0x197, 0x198, 0x19b, 0x19e, 0x19f, 0x1a0, 0x1a1, 0x1a2, 0x1a3,
                                               0x1a5, 0x1a6, 0x1aa, 0x1c7, 0x1d6, 0x1d7, 0x274, 0x276, 0x1dd, 0x1de, 0x9ad};

// BALDR SKY Dive1 as sold in 2009 (BaldrSky.exe of 2009-03-12, id "BALDRSKY"). Its scripts and tables are turned into
// Dive2's as they are read, so what plays Dive2 plays it too.
// GameProfile::is_baldr_dive1 says when. Its builtin dispatcher has 401 cases (0x5f12a2), Dive2's (2009-11-10) 405.

// Whether the boot script has this release's builtin numbers. The Dive1 inside the Steam release has the same id, but its
// engine has two builtins more.
bool is_baldr_dive1_script(const Script& boot);
// A builtin id of Dive1 as Dive2's.
uint32_t baldr_dive1_builtin(uint32_t id);
// Dive1's Button.dat (868 rows) with Dive2's row numbers (892).
std::unique_ptr<DatTable> baldr_dive1_buttons(const DatTable& buttons);
// Where this Dive1 is for a Dive2 in dive2_folder: in it or beside it, whatever its folder is called; empty when it is
// not there. Dive2 takes the first half's pictures and voices from it, and its scripts ask whether it is installed
// (Dive2 0x414410: DIRECTORY of HKCU\Software\GIGA\BALDRSKY).
std::filesystem::path find_baldr_dive1(const std::filesystem::path& dive2_folder);

} // namespace nexas
