#pragma once

#include <map>
#include <string>

namespace nexas {

// The texts まじこい.exe itself shows (info lines, key names, the save list ...). The player has the Japanese ones built in;
// Majikoi! Love Me Seriously! is the same program (same build time, same addresses) with these texts translated, so its
// own are read from its .exe.
class ProgramText {
public:
    ProgramText() = default;
    // path: the .exe System.dat names.
    explicit ProgramText(const std::string& path);

    // The program's text for a Japanese one; the Japanese one itself when the program is not translated.
    const std::string& get(const std::string& japanese) const;
    // The program asks for fonts of the Western character set: the bytes 0xA1..0xDF are Latin-1 characters, not half-width
    // kana. The font that comes with the English game has its symbols there (0xB2 is a note, 0xA9 a star).
    bool latin() const { return latin_; }

private:
    std::map<std::string, std::string> texts_;
    bool latin_ = false;
};

} // namespace nexas
