#pragma once

#include <cstdint>
#include <string>
#include <vector>
#include <memory>

namespace nexas {

struct ScriptCode {
    uint32_t opcode;
    uint32_t operand;
};

struct ScriptDialogue {
    std::string speaker;
    std::string message;
    int code_index;
};

struct ScriptFunctionDef {
    int id = 0;
    std::vector<int> param_vars;
    std::vector<int> param_defaults;
};

struct ScriptUserFunc {
    uint32_t id = 0;
    std::vector<ScriptCode> init_codes;
    std::vector<ScriptCode> codes;
    std::vector<std::string> strings;
    std::vector<ScriptFunctionDef> function_defs;
};

class Script {
public:
    static std::unique_ptr<Script> parse(const uint8_t* data, size_t size);
    static std::unique_ptr<Script> parse_majikoi_s(const uint8_t* data, size_t size);

    const std::vector<ScriptCode>& init_codes() const { return init_codes_; }
    const std::vector<ScriptCode>& codes() const { return codes_; }
    const std::vector<std::string>& strings() const { return strings_; }
    const std::vector<ScriptDialogue>& dialogues() const { return dialogues_; }
    const std::vector<ScriptFunctionDef>& function_defs() const { return function_defs_; }
    const std::vector<ScriptUserFunc>& user_functions() const { return user_functions_; }
    bool has_header() const { return has_header_; }

    const std::string& get_string(uint32_t index) const;

    // Builtin call operand ((argc << 16) | id) used for message display, 0 if none found.
    uint32_t message_func() const { return message_func_; }

private:
    Script() = default;
    bool parse_pc(const uint8_t* data, size_t size);
    bool parse_legacy(const uint8_t* data, size_t size);
    void extract_dialogues();

    uint32_t message_func_ = 0;
    std::vector<ScriptCode> init_codes_;
    std::vector<ScriptCode> codes_;
    std::vector<std::string> strings_;
    std::vector<ScriptDialogue> dialogues_;
    std::vector<ScriptFunctionDef> function_defs_;
    std::vector<ScriptUserFunc> user_functions_;
    bool has_header_ = false;
    static const std::string empty_;
};

} // namespace nexas
