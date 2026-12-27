#include "script.h"
#include <cstring>
#include <algorithm>
#include <map>

namespace nexas {

const std::string Script::empty_;

// Opcodes of the NeXAS stack VM (as seen in マジこい！ 2009 PC scripts)
static constexpr uint32_t OP_PUSH = 0;  // operand: literal value / string index
static constexpr uint32_t OP_TYPE = 5;  // follows OP_PUSH; operand 0 = int, 1 = string
static constexpr uint32_t OP_CALL = 7;  // operand: (argc << 16) | builtin id

static uint32_t read_u32(const uint8_t* p) {
    return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24);
}

const std::string& Script::get_string(uint32_t index) const {
    if (index < strings_.size()) return strings_[index];
    return empty_;
}

// PC layout (マジこい！ 2009 and other Win releases):
//   u32 code_count, code_count * {u32 opcode, u32 operand},
//   u32 string_count, string_count * NUL-terminated Shift-JIS strings,
//   trailer (local variable names etc., not needed yet).
bool Script::parse_pc(const uint8_t* data, size_t size) {
    size_t pos = 0;
    uint32_t code_count = read_u32(data);
    pos = 4;
    if (code_count > (size - pos) / 8) return false;

    size_t str_pos = pos + (size_t)code_count * 8;
    if (str_pos + 4 > size) return false;
    uint32_t str_count = read_u32(data + str_pos);
    str_pos += 4;
    if (str_count > size - str_pos) return false;

    std::vector<std::string> strings;
    strings.reserve(str_count);
    for (uint32_t i = 0; i < str_count; ++i) {
        const void* nul = memchr(data + str_pos, 0, size - str_pos);
        if (!nul) return false;
        size_t len = (const uint8_t*)nul - (data + str_pos);
        strings.emplace_back(reinterpret_cast<const char*>(data + str_pos), len);
        str_pos += len + 1;
    }

    codes_.clear();
    codes_.reserve(code_count);
    for (uint32_t i = 0; i < code_count; ++i) {
        codes_.push_back({read_u32(data + pos), read_u32(data + pos + 4)});
        pos += 8;
    }

    // Every string push is (PUSH idx)(TYPE 1); reject if the counts disagree,
    // which means this is some other layout.
    if (str_count > 0) {
        uint32_t refs = 0;
        for (size_t i = 0; i + 1 < codes_.size(); ++i) {
            if (codes_[i].opcode == OP_PUSH && codes_[i + 1].opcode == OP_TYPE &&
                codes_[i + 1].operand == 1) {
                if (codes_[i].operand >= str_count) { codes_.clear(); return false; }
                ++refs;
            }
        }
        if (refs == 0) { codes_.clear(); return false; }
    }

    strings_ = std::move(strings);
    function_defs_.clear();
    // Optional trailer (Majikoi generation): u32 var_name_count, NUL-terminated var names,
    // then u32 func_count, func_count * {i32 id, i32 param_vars[8], i32 param_defaults[8]} (68B each).
    if (str_pos + 4 <= size) {
        size_t p = str_pos;
        uint32_t var_count = read_u32(data + p);
        p += 4;
        bool ok = var_count <= size - p;
        for (uint32_t i = 0; ok && i < var_count; ++i) {
            const void* nul = memchr(data + p, 0, size - p);
            if (!nul) { ok = false; break; }
            p = static_cast<size_t>((const uint8_t*)nul - data) + 1;
        }
        if (ok && p + 4 <= size) {
            uint32_t fn_count = read_u32(data + p);
            p += 4;
            if (fn_count <= (size - p) / 68) {
                std::vector<ScriptFunctionDef> defs;
                defs.reserve(fn_count);
                for (uint32_t i = 0; i < fn_count; ++i, p += 68) {
                    ScriptFunctionDef def;
                    def.id = static_cast<int32_t>(read_u32(data + p));
                    for (int k = 0; k < 8; ++k) {
                        int32_t slot = static_cast<int32_t>(read_u32(data + p + 4 + k * 4));
                        if (slot < 0) break;
                        def.param_vars.push_back(slot);
                        def.param_defaults.push_back(static_cast<int32_t>(read_u32(data + p + 36 + k * 4)));
                    }
                    defs.push_back(std::move(def));
                }
                function_defs_ = std::move(defs);
            }
        }
    }
    return true;
}

// Older heuristic parser (length-prefixed strings, optional VER header).
// Kept as a fallback for layouts not verified yet.
bool Script::parse_legacy(const uint8_t* data, size_t size) {
    size_t pos = 0;
    bool has_ver = false;
    if (size >= 9 && data[0] == 'V' && data[1] == 'E' && data[2] == 'R') {
        has_ver = true;
        pos = 9;
        if (pos + 4 > size) return false;
        uint32_t unk_count = read_u32(data + pos);
        pos += 4 + (size_t)unk_count * 4;
    } else if (size >= 13 && data[4] == 'V' && data[5] == 'E' && data[6] == 'R') {
        has_ver = true;
        pos = 13;
        if (pos + 4 > size) return false;
        uint32_t unk_count = read_u32(data + pos);
        pos += 4 + (size_t)unk_count * 4;
    }

    if (pos + 4 > size) return false;
    uint32_t init_code_count = read_u32(data + pos);
    if (init_code_count > size / 8) return false;

    bool use_64bit_counts = false;
    size_t test_pos_32 = pos + 4 + (size_t)init_code_count * 8;
    size_t test_pos_64 = pos + 8 + (size_t)init_code_count * 8;
    if (test_pos_32 + 4 <= size) {
        uint32_t next_count = read_u32(data + test_pos_32);
        if (next_count > 0 && next_count < size / 8) {
            pos += 4;
        } else if (test_pos_64 + 4 <= size) {
            uint32_t next_count_64 = read_u32(data + test_pos_64);
            if (next_count_64 > 0 && next_count_64 < size / 8) {
                use_64bit_counts = true;
                pos += 8;
            } else {
                pos += 4;
            }
        } else {
            pos += 4;
        }
    } else {
        pos += 4;
    }

    for (uint32_t i = 0; i < init_code_count && pos + 8 <= size; ++i) {
        init_codes_.push_back({read_u32(data + pos), read_u32(data + pos + 4)});
        pos += 8;
    }

    if (pos + 4 > size) return true;
    uint32_t code_count = read_u32(data + pos);
    pos += use_64bit_counts ? 8 : 4;
    if (code_count > size / 8) {
        init_codes_.clear();
        pos = has_ver ? pos : 4;
        code_count = init_code_count;
    }

    for (uint32_t i = 0; i < code_count && pos + 8 <= size; ++i) {
        codes_.push_back({read_u32(data + pos), read_u32(data + pos + 4)});
        pos += 8;
    }

    if (pos + 4 > size) return true;
    uint32_t str_count = read_u32(data + pos);
    pos += use_64bit_counts ? 8 : 4;
    if (str_count > 1000000) return true;

    for (uint32_t i = 0; i < str_count && pos + 4 <= size; ++i) {
        uint32_t slen = read_u32(data + pos);
        pos += 4;
        if (slen == 0 || pos + slen > size) break;
        strings_.emplace_back(reinterpret_cast<const char*>(data + pos), slen - 1);
        pos += slen;
    }
    return true;
}

std::unique_ptr<Script> Script::parse(const uint8_t* data, size_t size) {
    if (!data || size < 16) return nullptr;

    auto script = std::unique_ptr<Script>(new Script());
    if (!script->parse_pc(data, size)) {
        script->init_codes_.clear();
        script->codes_.clear();
        script->strings_.clear();
        if (!script->parse_legacy(data, size)) return nullptr;
    }
    script->extract_dialogues();
    return script;
}

// Majikoi S (2012) script container (DATA: 264/264 files in Script.pac and Update3.pac parse to exact EOF):
//   u32 init_code_count, init_code_count * {u32 op, u32 val},
//   u32 main_code_count, main_code_count * {u32 op, u32 val},
//   u32 str_count, str_count * NUL-terminated CP932 strings,
//   u32 int_var_count, int_var_count * NUL-terminated names,
//   u32 str_var_count, str_var_count * NUL-terminated names,
//   u32 fn_count, fn_count * 68B ScriptFunctionDef,
//   optional trailing user-defined functions: {u32 uid, <same chunk>} (called as builtin 0x8000 + uid).
static bool skip_nul_strings(const uint8_t* data, size_t size, size_t& pos, uint32_t count) {
    if (count > size - pos) return false;
    size_t p = pos;
    for (uint32_t i = 0; i < count; ++i) {
        const void* nul = memchr(data + p, 0, size - p);
        if (!nul) return false;
        p = static_cast<size_t>(static_cast<const uint8_t*>(nul) - data) + 1;
    }
    pos = p;
    return true;
}

static bool parse_majikoi_s_chunk(const uint8_t* data, size_t size, size_t& pos,
                                  std::vector<ScriptCode>& init_codes,
                                  std::vector<ScriptCode>& codes,
                                  std::vector<std::string>& strings,
                                  std::vector<ScriptFunctionDef>& fn_defs, bool may_be_cut) {
    if (pos + 4 > size) return false;
    uint32_t init_count = read_u32(data + pos);
    pos += 4;
    if (init_count > (size - pos) / 8) return false;
    init_codes.reserve(init_count);
    for (uint32_t i = 0; i < init_count; ++i, pos += 8)
        init_codes.push_back({read_u32(data + pos), read_u32(data + pos + 4)});

    if (pos + 4 > size) return false;
    uint32_t main_count = read_u32(data + pos);
    pos += 4;
    if (main_count > (size - pos) / 8) return false;
    codes.reserve(main_count);
    for (uint32_t i = 0; i < main_count; ++i, pos += 8)
        codes.push_back({read_u32(data + pos), read_u32(data + pos + 4)});

    if (pos + 4 > size) return false;
    uint32_t str_count = read_u32(data + pos);
    pos += 4;
    if (str_count > size - pos) return false;
    strings.reserve(str_count);
    for (uint32_t i = 0; i < str_count; ++i) {
        const void* nul = memchr(data + pos, 0, size - pos);
        if (!nul) return false;
        size_t len = static_cast<const uint8_t*>(nul) - (data + pos);
        strings.emplace_back(reinterpret_cast<const char*>(data + pos), len);
        pos += len + 1;
    }

    // __global.bin is 16 zero bytes (init=0, main=0, str=0, int_var=0).
    if (pos == size) return true;
    if (pos + 4 > size) return false;
    uint32_t int_var_count = read_u32(data + pos);
    pos += 4;
    if (pos == size && int_var_count == 0) return true;

    // DATA (Update3.pac English patch quirk): in 89/264 files the patcher wrote int_var_count = 0x2029
    // instead of Script.pac's 0x0129 while keeping 297 NUL-terminated names.
    auto try_tail = [&](uint32_t iv_count, size_t& out_pos, std::vector<ScriptFunctionDef>& out_defs) -> bool {
        size_t p = pos;
        if (!skip_nul_strings(data, size, p, iv_count)) return false;
        if (p + 4 > size) return false;
        uint32_t str_var_count = read_u32(data + p);
        p += 4;
        if (!skip_nul_strings(data, size, p, str_var_count)) return false;
        if (p + 4 > size) return false;
        uint32_t fn_count = read_u32(data + p);
        p += 4;
        if (fn_count > (size - p) / 68) return false;
        size_t end_p = p + static_cast<size_t>(fn_count) * 68;
        if (end_p != size && (end_p + 4 > size || read_u32(data + end_p) > 0x7fff)) return false; // the next function's number
        out_defs.clear();
        out_defs.reserve(fn_count);
        for (uint32_t i = 0; i < fn_count; ++i, p += 68) {
            ScriptFunctionDef def;
            def.id = static_cast<int32_t>(read_u32(data + p));
            for (int k = 0; k < 8; ++k) {
                int32_t slot = static_cast<int32_t>(read_u32(data + p + 4 + k * 4));
                if (slot < 0) break;
                def.param_vars.push_back(slot);
                def.param_defaults.push_back(static_cast<int32_t>(read_u32(data + p + 36 + k * 4)));
            }
            out_defs.push_back(std::move(def));
        }
        out_pos = p;
        return true;
    };

    size_t tail_pos = pos;
    if (try_tail(int_var_count, tail_pos, fn_defs) || (int_var_count == 0x2029u && try_tail(0x0129u, tail_pos, fn_defs))) {
        pos = tail_pos;
        return true;
    }
    // DATA (Update3.pac of the English patch for the A-1 sold alone): 34 of its 86 scripts end one byte before the end of
    // the last int variable's name. What is gone is the string variables' names, for debugging only, and the function
    // table: in the game's own copies of these 34 no function takes a parameter, so nothing is missed without it.
    if (may_be_cut && int_var_count <= size - pos && data[size - 1] != 0 &&
        static_cast<uint32_t>(std::count(data + pos, data + size, uint8_t{0})) < int_var_count) {
        fn_defs.clear();
        pos = size;
        return true;
    }
    return false;
}

std::unique_ptr<Script> Script::parse_majikoi_s(const uint8_t* data, size_t size) {
    if (!data || size < 16) return nullptr;

    auto script = std::unique_ptr<Script>(new Script());
    // From the end of 2022 on: "VER-1.00", a zero byte, two numbers (1, 0), then as before.
    size_t pos = 0;
    script->has_header_ = size >= 33 && memcmp(data, "VER-1.00", 9) == 0;
    if (script->has_header_) pos = 17;
    if (!parse_majikoi_s_chunk(data, size, pos, script->init_codes_, script->codes_,
                               script->strings_, script->function_defs_, true))
        return nullptr;

    while (pos + 4 <= size) {
        ScriptUserFunc uf;
        uf.id = read_u32(data + pos);
        pos += 4;
        if (!parse_majikoi_s_chunk(data, size, pos, uf.init_codes, uf.codes,
                                   uf.strings, uf.function_defs, false))
            break;
        script->user_functions_.push_back(std::move(uf));
    }
    script->extract_dialogues();
    return script;
}

// Walk the code like the VM does, keeping only pushed literals on a stack,
// and record builtin calls. The message builtin is the one called most often
// with (…, speaker string, message string) as its last two arguments
// (0x159 with 4 args in マジこい！); detecting it keeps this working when the
// builtin id differs between engine versions.
void Script::extract_dialogues() {
    dialogues_.clear();
    if (codes_.empty() || strings_.empty()) return;

    struct Value { bool is_string; uint32_t v; };
    struct Call { size_t code_index; uint32_t func; uint32_t speaker; uint32_t message; };

    std::vector<Value> stack;
    std::vector<Call> calls;
    std::map<uint32_t, size_t> per_func;

    for (size_t i = 0; i < codes_.size(); ++i) {
        const auto& c = codes_[i];
        if (c.opcode == OP_PUSH && i + 1 < codes_.size() && codes_[i + 1].opcode == OP_TYPE) {
            stack.push_back({codes_[i + 1].operand == 1, c.operand});
            ++i;
            continue;
        }
        if (c.opcode == OP_CALL) {
            uint32_t argc = c.operand >> 16;
            uint32_t func = c.operand & 0xffff;
            if (argc >= 2 && stack.size() >= argc) {
                const Value& spk = stack[stack.size() - 2];
                const Value& msg = stack[stack.size() - 1];
                if (spk.is_string && msg.is_string &&
                    spk.v < strings_.size() && msg.v < strings_.size()) {
                    calls.push_back({i, c.operand, spk.v, msg.v});
                    ++per_func[c.operand];
                }
            }
            stack.resize(stack.size() >= argc ? stack.size() - argc : 0);
            continue;
        }
        // Any other opcode ends the current argument list as far as we can tell.
        stack.clear();
    }

    if (per_func.empty()) return;
    auto best = std::max_element(per_func.begin(), per_func.end(),
        [](const auto& a, const auto& b) { return a.second < b.second; });
    message_func_ = best->first;

    for (const auto& call : calls) {
        if (call.func != message_func_) continue;
        ScriptDialogue dlg;
        dlg.speaker = strings_[call.speaker];
        dlg.message = strings_[call.message];
        dlg.code_index = (int)call.code_index;
        dialogues_.push_back(std::move(dlg));
    }
}

} // namespace nexas
