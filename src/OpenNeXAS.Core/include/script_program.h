#pragma once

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
    static std::unique_ptr<ScriptProgram> load(const std::string& name, const uint8_t* data, size_t size);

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
    // Variable slots that receive a function's call arguments. The compiler emits
    // "op0 N, op0 slot1, op0 slot2, …" right before "op27 N".
    std::map<int, std::vector<int>> function_params;

    const std::string& str(int index) const;

private:
    void analyse();
};

} // namespace nexas
