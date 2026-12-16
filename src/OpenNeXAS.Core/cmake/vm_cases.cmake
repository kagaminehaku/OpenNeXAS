# Writes the builtin ids each generation's VM has a case for, read from its dispatcher file, so the
# support check (support_check.cpp) can tell which builtins a game calls that the player ignores.
# Run as: cmake -DSRC_MAJIKOI=<script_vm_majikoi.cpp> -DSRC_AOZORA=<script_vm_aozora.cpp>
#               -DSRC_PARFAIT=<script_vm_parfait.cpp> -DOUT=<vm_cases.inc> -P vm_cases.cmake

# The body of the function whose header starts with `marker` in `file`, up to the first line that
# is a lone closing brace at column 0 (the function's end).
function(section file marker out)
    file(READ "${file}" text)
    string(FIND "${text}" "${marker}" a)
    if(a EQUAL -1)
        message(FATAL_ERROR "vm_cases: ${marker} not found in ${file}")
    endif()
    string(SUBSTRING "${text}" ${a} -1 rest)
    string(REGEX MATCH "\r?\n}\r?\n" closing "${rest}")
    string(FIND "${rest}" "${closing}" b)
    if(closing STREQUAL "" OR b EQUAL -1)
        set(${out} "${rest}" PARENT_SCOPE)
    else()
        string(SUBSTRING "${rest}" 0 ${b} part)
        set(${out} "${part}" PARENT_SCOPE)
    endif()
endfunction()

# The case labels of one section as C++ array items: builtin::Name or 0xNNN.
function(case_items part out)
    string(REGEX MATCHALL "case (builtin::[A-Za-z0-9_]+|0x[0-9a-fA-F]+)[ ]*:" labels "${part}")
    set(items "")
    foreach(l IN LISTS labels)
        string(REGEX REPLACE "^case (builtin::[A-Za-z0-9_]+|0x[0-9a-fA-F]+)[ ]*:$" "\\1" id "${l}")
        string(APPEND items "    ${id},\n")
    endforeach()
    set(${out} "${items}" PARENT_SCOPE)
endfunction()

section("${SRC_MAJIKOI}" "bool ScriptVm::call_builtin(const" majikoi)
section("${SRC_AOZORA}" "bool ScriptVm::call_builtin_aozora(" aozora)
section("${SRC_PARFAIT}" "bool ScriptVm::call_builtin_parfait(" parfait)
section("${SRC_MAJIKOI_S}" "bool ScriptVm::call_builtin_majikoi_s(" majikoi_s)
case_items("${majikoi}" m)
case_items("${aozora}" a)
case_items("${parfait}" p)
case_items("${majikoi_s}" ms)

set(body "// Generated from script_vm_majikoi.cpp / _aozora.cpp / _parfait.cpp / _majikoi_s.cpp by cmake/vm_cases.cmake; do not edit.\n")
string(APPEND body "static const uint32_t kMajikoiCases[] = {\n${m}};\n")
string(APPEND body "static const uint32_t kAozoraCases[] = {\n${a}};\n")
string(APPEND body "static const uint32_t kParfaitCases[] = {\n${p}};\n")
string(APPEND body "static const uint32_t kMajikoiSCases[] = {\n${ms}};\n")
file(WRITE "${OUT}" "${body}")
