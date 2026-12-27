#pragma once

#include "formats.h"

#include <memory>

namespace nexas {

// Material Brave (2012), read as Majikoi S: its tables in Majikoi S's order.
constexpr int MaterialBraveColumns = 757; // of System.dat

std::unique_ptr<DatTable> material_brave_columns(const DatTable& system);
// Null for a table of another size.
std::unique_ptr<DatTable> material_brave_buttons(const DatTable& buttons);

} // namespace nexas
