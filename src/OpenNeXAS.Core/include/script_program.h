#pragma once

#include "profile.h"

#include <cstdint>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

namespace nexas {

// A loaded script file: flat code arrays, its UTF-8 strings and its function table.
class ScriptProgram {
public:
    static std::unique_ptr<ScriptProgram> load(const std::string& name, const uint8_t* data, size_t size,
                                               Generation generation = Generation::Majikoi);

    std::string name;
    std::vector<uint32_t> ops;
    std::vector<uint32_t> operands;
    std::vector<std::string> strings;

    // Function number (operand of op 27) → code index of that op 27.
    std::map<int, int> functions;
    // Code indices of all function starts, in file order.
    std::vector<int> function_starts;
    // Functions called with builtin 0x16c from this file (subroutines, not scenes).
    std::set<int> local_call_targets;
    // Variable slots (and default values for sentinel 99999) that receive a function's call arguments,
    // read from the .bin trailer function table (exe 0x51f6b0).
    std::map<int, std::vector<int>> function_params;
    std::map<int, std::vector<int>> function_defaults;

    const std::string& str(int index) const;

private:
    void analyse(Generation generation);
};

} // namespace nexas
