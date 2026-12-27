#pragma once

#include "formats.h"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace nexas {

// Fossette (2006-12-26, 231 builtins) lies between Aozora (2006) and Majikoi (2009): its scripts are of Aozora's kind with a
// few builtins more, its tables are fixed records like Aozora's, but its interface is already Majikoi's: Button.dat rows and
// Interface.spm animations named in System.dat. So its tables are turned into Majikoi's as they are read, and its builtins
// into Aozora's.

constexpr size_t FossetteSystemSize = 4300;
bool is_fossette_system(const std::vector<uint8_t>& system);

// System.dat with Majikoi's columns. A number Fossette has not is FossetteNoNumber.
constexpr int32_t FossetteNoNumber = INT32_MIN;
std::unique_ptr<DatTable> fossette_system(const std::vector<uint8_t>& system);
// Another table (its name in lower case) with Majikoi's columns, or null.
std::unique_ptr<DatTable> fossette_table(const std::string& lower_name, const uint8_t* data, size_t size);

// Aozora's number of a builtin; what Aozora has not becomes 0x800 + the id.
uint32_t fossette_builtin(uint32_t id);

} // namespace nexas
