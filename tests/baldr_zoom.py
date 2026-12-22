#!/usr/bin/env python3
"""BALDR SKY Steam 0x0ff screen-zoom tween restart checks (numeric only).

White-box rig: opens the game in separate fresh temporary save directories and
drives the real Game::present() screen-tween scheduling. Checks:
  1. four axes (zoom x/y, centre x/y) restart from the current value when the
     same target is requested again with a new duration;
  2. a repeated same-target call with time 0 snaps all four axes at once;
  3. restore puts the saved screen targets in place immediately even when the
     live tween was already targeting the same values;
  4. a background reset to the defaults still lands immediately.
Prints only aggregate checks/failures and per-scenario numeric values; exits
nonzero on any mismatch.

Usage: python3 tests/baldr_zoom.py <game-dir> [--build <private-build-dir>]
"""
import subprocess
import sys
import tempfile
from pathlib import Path

RIG = r"""
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#define private public
#include "game.h"
#include "json.h"
#include "opcodes.h"
#include "script_program.h"
#include "script_vm.h"
#undef private

using namespace nexas;

static int milli(double v) { return static_cast<int>(std::llround(v * 1000.0)); }

struct ZoomRig {
    Game g;
    bool open(const std::string& game, const std::string& saves) {
        std::filesystem::create_directories(saves);
        return g.open(game, saves, saves + "/settings.json", "") && g.engine_.is_open();
    }
    // Runs the actual BALDR SKY Steam 0x0ff builtin with six arguments through a
    // synthetic ScriptVm bound to the open Game's SceneState. The script time is
    // in the exe's frames-as-3/5 units: 10 -> 6 frames = 100 ms, 20 -> 200 ms,
    // 100 -> 60 frames = 1000 ms.
    bool zoom(int time_units, int sx, int sy, int cx, int cy, bool baldr = true) {
        ScriptProgram prog;
        prog.functions[0] = 0;
        ScriptVm vm([&](const std::string&) { return &prog; }, g.engine_.scene());
        vm.baldr_sky = baldr;
        prog.ops = {op::FuncStart};
        prog.operands = {0};
        for (uint32_t value : {static_cast<uint32_t>(time_units), static_cast<uint32_t>(sx),
                               static_cast<uint32_t>(sy), static_cast<uint32_t>(cx),
                               static_cast<uint32_t>(cy), 0u}) {
            prog.ops.insert(prog.ops.end(), {op::LoadImm, op::PushArg});
            prog.operands.insert(prog.operands.end(), {value, 0});
        }
        prog.ops.insert(prog.ops.end(), {op::Call, op::Return});
        prog.operands.insert(prog.operands.end(), {0x0ffu | (6u << 16), 0});
        if (!vm.start("test", 0)) return false;
        return vm.run().kind == WaitKind::Ended;
    }
    std::array<int, 4> viewState() {
        const int64_t t = g.now_;
        return {milli(g.view_.zoom_x.at(t)), milli(g.view_.zoom_y.at(t)),
                static_cast<int>(std::llround(g.view_.cx.at(t))),
                static_cast<int>(std::llround(g.view_.cy.at(t)))};
    }
};

static int checks = 0, failures = 0;

static void expect4(const char* name, const std::array<int, 4>& got,
                    const std::array<int, 4>& want) {
    ++checks;
    const bool ok = got == want;
    if (!ok) ++failures;
    std::printf("%s got=%d,%d,%d,%d want=%d,%d,%d,%d ok=%d\n", name, got[0], got[1],
                got[2], got[3], want[0], want[1], want[2], want[3], ok ? 1 : 0);
}

int main(int argc, char** argv) {
    if (argc < 3) return 90;
    const std::string game = argv[1];
    const std::string root = argv[2];

    // 1. Repeated same target with a longer duration restarts all four axes from
    //    the midpoint at t=50 ms: linear 1.1 -> 1.2 over 200 ms is 1.15 at t=150,
    //    and 450 -> 500 / 250 -> 200 over 200 ms are 475 / 225 at t=150.
    {
        ZoomRig r;
        if (!r.open(game, root + "/s1")) return 91;
        r.g.now_ = 0;
        if (!r.zoom(10, 120, 120, 500, 200)) return 101;
        r.g.present();
        r.g.now_ = 50;
        r.g.present();
        expect4("restart_mid", r.viewState(), {1100, 1100, 450, 250});
        if (!r.zoom(20, 120, 120, 500, 200)) return 102;
        r.g.present();
        r.g.now_ = 150;
        r.g.present();
        expect4("restart_after", r.viewState(), {1150, 1150, 475, 225});
    }

    // 2. Repeated same target with time 0 snaps all four axes immediately.
    {
        ZoomRig r;
        if (!r.open(game, root + "/s2")) return 92;
        r.g.now_ = 0;
        if (!r.zoom(10, 120, 120, 500, 200)) return 103;
        r.g.present();
        r.g.now_ = 50;
        r.g.present();
        expect4("instant_mid", r.viewState(), {1100, 1100, 450, 250});
        if (!r.zoom(0, 120, 120, 500, 200)) return 104;
        r.g.present();
        expect4("instant_after", r.viewState(), {1200, 1200, 500, 200});
    }

    // 3. Restore snaps saved screen targets even if the live tween already had
    //    the same target (restore sets *_ms to 0, so the new serial must apply).
    {
        ZoomRig r;
        if (!r.open(game, root + "/s3")) return 93;
        r.g.now_ = 0;
        if (!r.zoom(100, 120, 120, 500, 200)) return 105;
        r.g.present();
        r.g.now_ = 100;
        r.g.present();
        Json save = r.g.engine_.capture(false);
        if (!r.g.engine_.restore(save)) return 94;
        r.g.present();
        expect4("restore_after", r.viewState(), {1200, 1200, 500, 200});
    }

    // 4. Background reset path: targets change back to the defaults, so the
    //    ordinary target-difference path still snaps immediately.
    {
        ZoomRig r;
        if (!r.open(game, root + "/s4")) return 95;
        r.g.now_ = 0;
        if (!r.zoom(100, 120, 120, 500, 200)) return 106;
        r.g.present();
        r.g.now_ = 100;
        r.g.present();
        auto& s = r.g.engine_.scene().screen;
        s.zoom_x = s.zoom_y = 1.0;
        s.cx = 400.0;
        s.cy = 300.0;
        s.zoom_ms = 0;
        s.zoom_easing = 0;
        r.g.present();
        expect4("reset_after", r.viewState(), {1000, 1000, 400, 300});
    }

    // 5. Other Majikoi-family profiles keep their existing scheduling: repeating
    //    the same target does not carry a BALDR restart serial.
    {
        ZoomRig r;
        if (!r.open(game, root + "/s5")) return 107;
        r.g.now_ = 0;
        if (!r.zoom(10, 120, 120, 500, 200, false)) return 108;
        r.g.present();
        r.g.now_ = 50;
        r.g.present();
        expect4("isolation_mid", r.viewState(), {1100, 1100, 450, 250});
        if (!r.zoom(20, 120, 120, 500, 200, false)) return 109;
        r.g.present();
        r.g.now_ = 150;
        r.g.present();
        expect4("isolation_after", r.viewState(), {1200, 1200, 500, 200});
    }

    std::printf("checks=%d failures=%d\n", checks, failures);
    return failures ? 1 : 0;
}
"""


def main():
    if len(sys.argv) < 2:
        print("usage=baldr_zoom.py <game-dir> [--build <build-dir>]")
        return 2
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
        src = Path(tmp) / "baldr_zoom_rig.cpp"
        exe = Path(tmp) / "baldr_zoom_rig"
        src.write_text(RIG)
        build_cmd = ["c++", "-std=c++17", "-I", str(include), str(src),
                     "-L", str(build), "-lnexas_core",
                     "-Wl,-rpath," + str(build), "-o", str(exe)]
        built = subprocess.run(build_cmd, capture_output=True, timeout=300)
        if built.returncode != 0:
            print("compile_failed=1")
            return 3
        saves = Path(tmp) / "saves"
        saves.mkdir()
        run = subprocess.run([str(exe), str(game), str(saves)],
                             capture_output=True, text=True, timeout=300)
    for line in run.stdout.splitlines():
        if line.startswith(("restart_", "instant_", "restore_", "reset_", "isolation_", "checks=")):
            print(line)
    if run.returncode != 0:
        print(f"rig_exit={run.returncode}")
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
