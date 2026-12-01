#pragma once

#include "json.h"

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace nexas {

// NeXAS games come in generations that differ in their table format, sprites, builtins and boot.
// Each is named after the first game of it OpenNeXAS met:
//   Parfait  (2005)  Table.pac with *Info.dat fixed-size records, .bmp images, .wav music, no System.bin
//   Aozora   (2006)  Config.pac, System.dat of 0x80-byte string cells, other tables fixed-size records, .ani sprites
//   Majikoi  (2009-) Config.pac tables with a column header (DatTable), System.dat one settings row, .spm sprites
// Only Majikoi plays; for the others the profile says what was found and the player stops with a message.
enum class Generation { Unknown, Parfait, Aozora, Majikoi };

const char* generation_name(Generation g);

// What a game folder says about itself, read before anything runs.
struct GameProfile {
    Generation generation = Generation::Unknown;
    std::string exe, id, title, version, font;  // System.dat 0, 1, 2, 3, 13
    int width = 800, height = 600;                // System.dat 11, 12
    std::string boot_script;                      // System.dat 65: the script run first (function 66)
    int boot_function = 0;
    std::vector<std::string> tables, sprites;     // System.dat 81-102 (.dat) and 103-113 (.spm)
    int window_x = 0, window_y = 0;               // System.dat 117, 118: message window
    std::vector<std::string> notes;               // what could not be read, for the tools' reports

    bool playable() const { return generation == Generation::Majikoi && !boot_script.empty(); }

    // read: a file by name (case-insensitive) from any archive; archives: the .pac names without extension.
    static GameProfile detect(const std::string& game_dir,
                              const std::function<std::optional<std::vector<uint8_t>>(const std::string&)>& read,
                              const std::vector<std::string>& archives);
    Json to_json() const;
};

} // namespace nexas
