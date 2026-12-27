#pragma once

#include "formats.h"

#include <cstdint>
#include <memory>

namespace nexas {

// BALDR SKY DiveX (2010, 706 builtins) and BALDR SKY Core Defender (2010, 403): the engine of BALDR SKY Dive2 (2009-11-10,
// 405 builtins) with a few things put in or left out. Their scripts and tables are turned into Dive2's as they are read.

// DiveX's Majikoi S-like script files hold Dive2's builtins under these numbers. What Dive2 has not becomes 0x800 + the id.
uint32_t baldr_divex_builtin(uint32_t id);
uint32_t core_defender_builtin(uint32_t id);
// DiveX's System.dat (505 columns) with Dive2's 496.
std::unique_ptr<DatTable> baldr_divex_columns(const DatTable& system);
// Button.dat (DiveX 1111 rows, Core Defender 234) with Dive2's row numbers (892).
std::unique_ptr<DatTable> baldr_divex_buttons(const DatTable& buttons);
std::unique_ptr<DatTable> core_defender_buttons(const DatTable& buttons);

} // namespace nexas
