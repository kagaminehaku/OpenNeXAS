#pragma once

#include "formats.h"

#include <memory>

namespace nexas {

// Sakaagari Hurricane (Sakahari.exe, 2008), read as Majikoi. Its builtins: script_vm_sakahari.cpp.

// Its Button.dat (263 rows) in the places of Majikoi's 310. nullptr when it is another table.
std::unique_ptr<DatTable> sakahari_buttons(const DatTable& buttons);

// Who speaks on the title and in the menus: a row of SystemVoice.dat (character, the global flag that opens it), in the
// settings under this number. Majikoi has no such rows; they are put after its voice switches.
constexpr int SakahariSystemVoiceRow = 300, SakahariSystemVoices = 6;

} // namespace nexas
