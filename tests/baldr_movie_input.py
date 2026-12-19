"""Mouse-button skip behavior at a movie wait (numeric results only).

White-box rig (like tests/baldr_typing.cpp): opens the game in a fresh
temporary save dir, forces the wait state to Movie, then sends a real
Game::pointer press for each mouse button and reports whether the
movie wait survived. No script sweep and no movie decoding. Prints
only per-button 0/1 outcomes; exits nonzero on any mismatch.
Expected (BALDR SKY Dive1): left and right presses end the movie
(their bytes [0x76fac4]/[0x76fabb] are tested at 0x5f75d1), a middle
press does not (byte [0x76faba] is not).
"""
import subprocess
import sys
import tempfile
from pathlib import Path

RIG = r"""
#include <cstdint>
#include <cstdio>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#define private public
#include "game.h"
#undef private

using namespace nexas;

int main(int argc, char** argv) {
    if (argc < 3) return 90;
    const std::string saves = argv[2];
    const std::string settings = saves + "/settings.json";
    for (int button = 0; button <= 2; ++button) {
        Game g;
        if (!g.open(argv[1], saves, settings, "")) return 91;
        for (int i = 0; i < 5; ++i) g.step(16);
        g.waiting_ = WaitKind::Movie;
        g.movie_start_ = 777;
        g.pointer(1, 400.0f, 300.0f, button);
        const bool still = g.waiting_.has_value() && *g.waiting_ == WaitKind::Movie &&
                           g.movie_start_ == 777;
        std::printf("%d=%d\n", button, still ? 1 : 0);
        std::fflush(stdout);
    }
    return 0;
}
"""


def main():
    game = Path(sys.argv[1]).resolve()
    repo = Path(__file__).resolve().parents[1]
    build_arg = "build/core"
    rest = sys.argv[2:]
    i = 0
    while i < len(rest):
        if rest[i] == "--build" and i + 1 < len(rest):
            build_arg = rest[i + 1]
            i += 2
        elif rest[i].startswith("--build="):
            build_arg = rest[i].split("=", 1)[1]
            i += 1
        else:
            i += 1
    build = Path(build_arg)
    if not build.is_absolute():
        build = repo / build
    include = repo / "src" / "OpenNeXAS.Core" / "include"
    with tempfile.TemporaryDirectory() as tmp:
        src = Path(tmp) / "baldr_movie_rig.cpp"
        exe = Path(tmp) / "baldr_movie_rig"
        src.write_text(RIG)
        build_cmd = ["c++", "-std=c++17", "-I", str(include), str(src),
                     "-L", str(build), "-lnexas_core",
                     "-Wl,-rpath," + str(build), "-o", str(exe)]
        if subprocess.run(build_cmd, capture_output=True, timeout=300).returncode != 0:
            print("failures=1")
            raise SystemExit(1)
        saves = Path(tmp) / "saves"
        saves.mkdir()
        run = subprocess.run([str(exe), str(game), str(saves)],
                             capture_output=True, text=True, timeout=300)
    results = {}
    for line in run.stdout.splitlines():
        if "=" in line:
            key, _, value = line.partition("=")
            try:
                results[int(key)] = int(value)
            except ValueError:
                pass
    for label, button in (("left", 0), ("right", 1), ("middle", 2)):
        print(f"{label}_still={results.get(button, -99)}")
    failures = 0
    if results.get(0) != 0:
        failures += 1
    if results.get(1) != 0:
        failures += 1
    if results.get(2) != 1:
        failures += 1
    print(f"failures={failures}")
    if failures:
        raise SystemExit(1)


if __name__ == "__main__":
    main()
