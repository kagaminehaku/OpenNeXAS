#include "baldr_dive1.h"
#include "pac_archive.h"
#include "text.h"

#include <algorithm>
#include <vector>

namespace nexas {

bool is_baldr_dive1_script(const Script& boot) {
    // DATA: System.bin #0 calls JumpFile (10 arguments) by number: 0x166 here, 0x16a in Dive2.
    constexpr uint32_t Call = 7, JumpFile = 10u << 16 | 0x166;
    const auto& codes = boot.codes();
    return std::any_of(codes.begin(), codes.end(), [&](const auto& c) { return c.opcode == Call && c.operand == JumpFile; });
}

uint32_t baldr_dive1_builtin(uint32_t id) {
    // EXE: the handlers of both dispatchers, with the functions they call, compared in order (Dive1 0x5f12a2 / 0x41b609,
    // tables 0x5f3e14 / 0x41cfd8; Dive2 0x60b160 / 0x41c22a, tables 0x60df94 / 0x41de40): Dive2 only added these, in its
    // own numbers. DATA: 340 of the 345 ids Dive1's scripts use take the same arguments in Dive2's; 0x0a8, 0x1d2, 0x1e3
    // and 0x27d got one more there, 0x0a9 three (ScriptVm::call_builtin). Between 0x1bb and 0x1be (battle, no case yet) the
    // functions do not tell which one is new.
    static constexpr uint32_t added[] = {0x02a, 0x02b, 0x02d, 0x0aa, // the engine's
                                         0x1a7, 0x1a8, 0x1a9, 0x1bd, 0x1c6, 0x1da, 0x1db, 0x1dc, 0x1dd, 0x1de, 0x1df,
                                         0x1f7, 0x1f8, 0x202, 0x213, 0x21e, 0x221, 0x229, 0x22c, 0x22d, 0x261, 0x281};
    for (uint32_t a : added)
        if (id >= a) ++id;
    return id;
}

std::unique_ptr<DatTable> baldr_dive1_buttons(const DatTable& buttons) {
    // DATA (both Button.dat, by place, picture and help text): the rows Dive2 added. 93-97 and 602 / 603 are the quick
    // settings panel, 664 the hardest difficulty (an empty row here), 707 "show the rest at once", 737 one colour for all
    // names, 748 the mascot's voice, 751 the voice speed.
    static constexpr int added[] = {29,  30,  93,  94,  95,  96,  97,  125, 126, 132, 133, 134, 197,
                                    566, 567, 602, 603, 707, 734, 736, 737, 748, 751, 752};
    constexpr int Rows = 868, Dive2Rows = 892, Empty = 587;
    if (buttons.count() != Rows) return nullptr;
    std::vector<int> from;
    for (int row = 0, next = 0; row < Dive2Rows; ++row)
        from.push_back(std::find(std::begin(added), std::end(added), row) != std::end(added) ? Empty : next++);
    return buttons.with_rows(from);
}

static bool is_dive1_folder(const std::filesystem::path& folder) {
    std::error_code ec;
    for (const char* name : {"BaldrSky.exe", "Visual.pac", "Voice.pac", "Script.pac"})
        if (!std::filesystem::is_regular_file(folder / name, ec)) return false;
    auto scripts = PacArchive::open((folder / "Script.pac").u8string());
    if (!scripts) return false;
    for (const auto& entry : scripts->entries()) {
        std::string name = sjis_to_utf8(entry.name);
        std::transform(name.begin(), name.end(), name.begin(), [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; });
        if (name != "system.bin") continue;
        auto data = scripts->read_entry(entry);
        auto boot = Script::parse(data.data(), data.size());
        return boot && is_baldr_dive1_script(*boot);
    }
    return false;
}

std::filesystem::path find_baldr_dive1(const std::filesystem::path& dive2_folder) {
    const std::filesystem::path beside = std::filesystem::absolute(dive2_folder / "x").parent_path().parent_path();
    for (const auto& where : {dive2_folder, beside}) {
        std::error_code ec;
        for (const auto& e : std::filesystem::directory_iterator(where, ec))
            if (e.is_directory(ec) && is_dive1_folder(e.path())) return e.path();
    }
    return {};
}

} // namespace nexas
