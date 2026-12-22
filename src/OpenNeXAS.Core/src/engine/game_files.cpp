#include "engine/engine_internal.h"
#include "game_files.h"
#include "opcodes.h"
#include "script_program.h"

#include <zlib.h>

namespace nexas {

// 0x582980: n is System.dat's string column n (StartUpTool.exe, Filechk.exe ...).
static std::string program_name(const GameProfile& profile, int index) {
    return index >= 1 && index <= 4 ? profile.text(index, "") : std::string();
}

// DATA (System.bin #0 of A-1 to A-5): every check is FileCrc(name, 1) != number, the name a string of the script or
// ProgramFile(n), a negative number written as n * -1.
static std::map<std::string, uint32_t> checked_files(const ScriptProgram& boot, const GameProfile& profile) {
    constexpr uint32_t FileCrc = 0x029, ProgramFile = 0x02a;
    std::map<std::string, uint32_t> wanted;
    const int size = static_cast<int>(boot.ops.size());
    auto is = [&](int i, uint32_t opcode, int operand) {
        return i >= 0 && i < size && boot.ops[i] == opcode && static_cast<int>(boot.operands[i]) == operand;
    };
    auto calls = [&](int i, uint32_t id) { return i >= 0 && i < size && boot.ops[i] == op::Call && (boot.operands[i] & 0xffffu) == id; };
    auto number = [&](int i) { return i >= 0 && i < size && boot.ops[i] == op::LoadImm ? static_cast<int>(boot.operands[i]) : -1; };
    for (int i = 4; i + 4 < size; ++i) {
        if (!calls(i, FileCrc) || !is(i - 1, op::PushArg, 0) || !is(i - 2, op::LoadImm, 1) || !is(i - 3, op::PushArg, 1)) continue;
        std::string name;
        if (const int s = number(i - 4); s >= 0 && s < static_cast<int>(boot.strings.size())) name = boot.strings[s];
        else if (calls(i - 4, ProgramFile) && is(i - 5, op::PushArg, 0)) name = program_name(profile, number(i - 6));
        if (name.empty() || !is(i + 1, op::Push, 0) || boot.ops[i + 2] != op::LoadImm) continue;
        uint32_t crc = boot.operands[i + 2];
        int next = i + 3;
        if (is(next, op::Push, 0) && is(next + 1, op::LoadImm, -1) && is(next + 2, op::Pop, 1) && is(next + 3, op::Mul, 0)) {
            crc = 0u - crc;
            next += 4;
        }
        if (is(next, op::Pop, 1) && next + 1 < size && boot.ops[next + 1] == op::CmpNe) wanted[lower_ascii(name)] = crc;
    }
    return wanted;
}

GameFiles::GameFiles(const std::string& game_dir, const GameProfile& profile, const ScriptProgram* boot)
    : game_dir_(game_dir), profile_(profile) {
    if (boot && profile.is_single_edition()) wanted_ = checked_files(*boot, profile);
}

uint32_t GameFiles::crc_at(const std::string& path) {
    auto it = crcs_.find(path);
    if (it != crcs_.end()) return it->second;
    auto data = read_binary_file(path);
    return crcs_[path] = data ? static_cast<uint32_t>(::crc32(0, data->data(), static_cast<uInt>(data->size()))) : 0;
}

std::string GameFiles::path(const std::string& name) {
    const std::string want = lower_ascii(name);
    if (auto it = paths_.find(want); it != paths_.end()) return it->second;
    std::string found;
    std::vector<std::string> programs;
    std::error_code ec;
    for (const auto& e : fs::directory_iterator(u8(game_dir_), ec)) {
        if (!e.is_regular_file(ec)) continue;
        const std::string file = path_utf8(e.path());
        if (lower_ascii(path_utf8(e.path().filename())) == want) found = file;
        const std::string ext = lower_ascii(path_utf8(e.path().extension()));
        if (ext == ".exe" || ext == ".bin") programs.push_back(file);
    }
    if (auto it = wanted_.find(want); found.empty() && it != wanted_.end())
        for (const auto& file : programs)
            if (crc_at(file) == it->second) {
                found = file;
                break;
            }
    return paths_[want] = found;
}

uint32_t GameFiles::crc(const std::string& name) {
    const std::string file = path(name);
    return file.empty() ? 0 : crc_at(file);
}

std::string GameFiles::program(int index) {
    // GetModuleFileName without its folder. The single editions run their engine from main.bin, SPARK! and the bundle
    // from the game's .exe.
    if (index == 0) return path("main.bin").empty() ? profile_.exe : "main.bin";
    return program_name(profile_, index);
}

const ProgramCode& GameFiles::code() {
    if (!code_) code_ = std::make_unique<ProgramCode>(path(program(0)), profile_);
    return *code_;
}

} // namespace nexas
