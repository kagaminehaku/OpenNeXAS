#pragma once

#include "json.h"

#include <atomic>
#include <string>

namespace nexas {

// Whether the player understands a game's data, found by reading it (no script is run): opcodes
// past the 60 the VM knows, builtins the game's scripts call that the VM has no case for
// (cmake/vm_cases.cmake), @ codes in the script text the message parser does not know or does
// not do as the exe does, and tables that do not parse or whose shape differs from the one the
// player was written against. Reads its own copies of the archives, so it can run on another
// thread while the game plays; `cancel` stops it early (the result is then null).
//
// {"Generation", "Scripts", "UnknownOps": [{"Op", "Count", "First"}], "UnhandledBuiltins": [{"Id",
//  "Count", "First"}], "UnknownTextCodes": [{"Code", "Count", "First"}], "ApproximateTextCodes":
//  [{"Code", "Count", "First", "Note"}], "Tables": [{"File", "Problem"}], "UnreadableScripts",
//  "BuiltinCalls" and "TextCodes" (how many were looked at), "Issues": count}
Json check_support(const std::string& game_dir, const std::atomic<bool>* cancel = nullptr,
                   const std::string& part = "");

// What the result depends on: the check's version, the VM's cases and each .pac's name, size and
// time. A saved result with the same key is still right.
std::string support_check_key(const std::string& game_dir, const std::string& part = "");

} // namespace nexas
