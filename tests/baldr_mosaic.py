#!/usr/bin/env python3
"""Numerical mosaic checks (tests/baldr_mosaic.cpp) against an existing core build.

Usage: python3 tests/baldr_mosaic.py <core-build-dir> <game-dir>

Refreshes baldr_effects_test in the given (isolated) build dir so the core
objects are current, compiles baldr_mosaic.cpp reusing that target's compile
and link commands under renamed outputs, and runs it with a fresh temporary
save directory. Prints only aggregate exit codes (the test itself is silent;
0 = pass, otherwise a case number from baldr_mosaic.cpp)."""
import os
import shlex
import subprocess
import sys
import tempfile


def substitute(command):
    return (command.replace("baldr_effects.cpp", "baldr_mosaic.cpp")
                   .replace("baldr_effects_test", "baldr_mosaic"))


def main():
    if len(sys.argv) != 3:
        print("usage: baldr_mosaic.py <core-build-dir> <game-dir>")
        return 2
    build_dir, game_dir = sys.argv[1], sys.argv[2]
    refresh = subprocess.run(["cmake", "--build", build_dir,
                              "--target", "baldr_effects_test"],
                             capture_output=True, text=True)
    if refresh.returncode != 0:
        print("build_refresh_exit", refresh.returncode)
        return refresh.returncode
    listing = subprocess.run(["ninja", "-C", build_dir, "-t", "commands",
                              "baldr_effects_test"],
                             capture_output=True, text=True)
    if listing.returncode != 0:
        print("ninja_listing_exit", listing.returncode)
        return listing.returncode
    def pick(lines, suffix):
        for line in reversed(lines):
            try:
                toks = shlex.split(line)
            except ValueError:
                continue
            if "-o" in toks and toks[toks.index("-o") + 1].endswith(suffix):
                return line
        return None

    lines = listing.stdout.splitlines()
    compile_cmd = pick(lines, "baldr_effects.cpp.o")
    link_cmd = pick(lines, "baldr_effects_test")
    if not compile_cmd or not link_cmd:
        print("commands_not_found", 1 if compile_cmd else 2)
        return 2
    for cmd in (compile_cmd, link_cmd):
        segments = [[]]
        for tok in shlex.split(substitute(cmd)):
            if tok == "&&":  # ninja chains chained rules with &&
                segments.append([])
            else:
                segments[-1].append(tok)
        args = next((s for s in segments if "-o" in s), segments[0])
        while args and args[0] == ":":
            args.pop(0)
        if "-o" in args:
            out_dir = os.path.dirname(args[args.index("-o") + 1])
            if out_dir:
                os.makedirs(os.path.join(build_dir, out_dir), exist_ok=True)
        run = subprocess.run(args, cwd=build_dir,
                             capture_output=True, text=True)
        if run.returncode != 0:
            print("step_exit", run.returncode)
            return run.returncode
    tmp_root = "/private/var/folders/r8/gj58tz5x10zc1wzj4px41jk00000gn/T/opencode"
    base = tmp_root if os.path.isdir(tmp_root) else None
    with tempfile.TemporaryDirectory(prefix="baldr-mosaic-", dir=base) as save_dir:
        exe = os.path.join(build_dir, "baldr_mosaic")
        result = subprocess.run([exe, game_dir, save_dir],
                                capture_output=True, text=True)
    print("baldr_mosaic_exit", result.returncode)
    return result.returncode


if __name__ == "__main__":
    sys.exit(main())
