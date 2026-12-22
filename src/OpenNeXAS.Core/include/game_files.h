#pragma once

#include "profile.h"
#include "program_code.h"

#include <cstdint>
#include <map>
#include <memory>
#include <string>

namespace nexas {

class ScriptProgram;

// The files beside the archives, for the builtins that ask about them (Majikoi A 0x00b..0x00d, 0x029, 0x02a). A program
// that was given another name (Japanese names often get lost on the way) is found by its content: the boot script compares
// each file it needs with a CRC-32 of its own, so the file with that CRC-32 is the one.
class GameFiles {
public:
    // boot: the script of profile.boot_script, null when it cannot be read.
    GameFiles(const std::string& game_dir, const GameProfile& profile, const ScriptProgram* boot);

    // Where the file is, "" when it is not there.
    std::string path(const std::string& name);
    // Its CRC-32, 0 when it is not there (0x029, kind 1).
    uint32_t crc(const std::string& name);
    // 0x02a: 0 = the running engine's own file name, 1..4 = the game's other programs.
    std::string program(int index);
    // The running engine's code.
    const ProgramCode& code();

private:
    uint32_t crc_at(const std::string& path);

    std::string game_dir_;
    const GameProfile& profile_;
    std::map<std::string, uint32_t> wanted_;   // lower-case name -> the boot script's number
    std::map<std::string, std::string> paths_; // lower-case name -> path()
    std::map<std::string, uint32_t> crcs_;     // path -> CRC-32
    std::unique_ptr<ProgramCode> code_;
};

} // namespace nexas
