# Writes the builtin ids each generation's VM has a case for, read from script_vm.cpp, so the
# support check (support_check.cpp) can tell which builtins a game calls that the player ignores.
# Run as: cmake -DSRC=<script_vm.cpp> -DOUT=<vm_cases.inc> -P vm_cases.cmake
file(READ "${SRC}" text)

# The part of the file between two function headers.
function(section start_marker end_marker out)
    string(FIND "${text}" "${start_marker}" a)
    if(a EQUAL -1)
        message(FATAL_ERROR "vm_cases: ${start_marker} not found in ${SRC}")
    endif()
    string(SUBSTRING "${text}" ${a} -1 rest)
    if(end_marker STREQUAL "")
        set(${out} "${rest}" PARENT_SCOPE)
        return()
    endif()
    string(FIND "${rest}" "${end_marker}" b)
    if(b EQUAL -1)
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

section("bool ScriptVm::call_builtin(const" "bool ScriptVm::message_wait(" majikoi)
section("bool ScriptVm::call_builtin_aozora(" "bool ScriptVm::call_builtin_parfait(" aozora)
section("bool ScriptVm::call_builtin_parfait(" "\n}\n" parfait)
case_items("${majikoi}" m)
case_items("${aozora}" a)
case_items("${parfait}" p)

set(body "// Generated from script_vm.cpp by cmake/vm_cases.cmake; do not edit.\n")
string(APPEND body "static const uint32_t kMajikoiCases[] = {\n${m}};\n")
string(APPEND body "static const uint32_t kAozoraCases[] = {\n${a}};\n")
string(APPEND body "static const uint32_t kParfaitCases[] = {\n${p}};\n")
file(WRITE "${OUT}" "${body}")
