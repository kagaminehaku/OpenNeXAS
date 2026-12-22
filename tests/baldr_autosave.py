"""Spoiler-free BALDR SKY autosave-yield checks (disposable temp save dirs).

Steam builtin 0x02c (Dive1 slot 0x02c 0x5f37b6 -> 0x5eec50 -> 0x5bc910) writes its
autosave synchronously and returns to the script without a wait state. The VM yields
WaitKind::Time, 0 with Scene.autosave set so the player can write the save; Game must
resume on its own instead of leaving an invisible click wait.

Gate bypass note: all 70 shipped 0x02c sites are currently behind `call 0x1a4` followed
by a conditional jump over 0x02c when 0x1a4 returns 0. Builtin 0x1a4 is unhandled in the
0x195..0x285 range and returns 0, so 0/70 sites are reached through the shipped scripts
in the current first-choice sweep (0/192 entries, 0 calls). This test does not change
0x1a4 or any game script; it deliberately bypasses the shipped gate by pointing a
disposable temp save at a real 0x02c instruction, then checks that the autosave slot 100
is written and that stepping without input reaches the next saveable wait. It also
checks the engine/runner still sees the raw Time 0 yield and that ordinary save/load
after the resumed wait still works. Only aggregates, IDs and booleans are printed; script
names and dialogue stay private.
"""
import argparse
import ctypes as ct
import json
import re
import subprocess
import tempfile
from pathlib import Path

AUTOSAVE_SLOT = 100
RESUME_FRAMES = 240
SITE_LIMIT = 8


class Fail(Exception):
    pass


def load_lib(build):
    lib = ct.CDLL(str(build / "libnexas_core.dylib"))
    lib.nexas_game_create.restype = ct.c_void_p
    lib.nexas_game_call.argtypes = [ct.c_void_p, ct.c_char_p]
    lib.nexas_game_call.restype = ct.c_char_p
    lib.nexas_game_open.argtypes = [ct.c_void_p, ct.c_char_p, ct.c_char_p, ct.c_char_p]
    lib.nexas_game_open.restype = ct.c_int
    lib.nexas_game_step.argtypes = [ct.c_void_p, ct.c_int32]
    lib.nexas_game_step.restype = ct.c_int
    lib.nexas_game_pointer.argtypes = [ct.c_void_p, ct.c_int32, ct.c_float, ct.c_float, ct.c_int32]
    lib.nexas_game_destroy.argtypes = [ct.c_void_p]
    lib.nexas_engine_create.restype = ct.c_void_p
    lib.nexas_engine_call.argtypes = [ct.c_void_p, ct.c_char_p]
    lib.nexas_engine_call.restype = ct.c_char_p
    lib.nexas_engine_destroy.argtypes = [ct.c_void_p]
    return lib


def find_02c_sites(tools, game):
    out = subprocess.run([str(tools), "calls", str(game), "0x02c", "100"],
                         text=True, errors="replace", stdout=subprocess.PIPE,
                         stderr=subprocess.DEVNULL, check=False)
    sites, seen = [], set()
    for line in out.stdout.splitlines():
        m = re.match(r"^(.+) #(\d+) @(\d+):", line)
        if not m:
            continue
        key = (m.group(1), int(m.group(2)))
        if key in seen:
            continue
        seen.add(key)
        sites.append((m.group(1), int(m.group(2)), int(m.group(3))))
        if len(sites) >= SITE_LIMIT:
            break
    if not sites:
        raise Fail("no 0x02c site found by nexas_tools calls")
    return sites


def click(lib, g):
    for kind in (0, 1, 2):
        lib.nexas_game_pointer(g, kind, ct.c_float(400.0), ct.c_float(300.0), 0)


def make_crafted_save(lib, game, site, saves):
    """Open BALDR SKY in a temp dir and craft a save whose VM starts at the real 0x02c op.

    This is the deliberate gate bypass for the shipped 0x1a4 guard (see module docstring):
    only the disposable temp save is rewritten; game scripts and data are never modified.
    """
    file_name, function, index = site
    g = lib.nexas_game_create()
    try:
        def call(op, **kw):
            return json.loads(lib.nexas_game_call(g, json.dumps(dict(Op=op, **kw)).encode()))

        if lib.nexas_game_open(g, str(game).encode(), str(saves).encode(),
                               str(saves / "settings.json").encode()) != 0:
            raise Fail("cannot open game in temporary save dir")
        if not call("StartScript", File=file_name, Function=function).get("Ok"):
            return None, "cannot start scene"
        reached = False
        for _ in range(600):
            lib.nexas_game_step(g, 16)
            if call("State").get("CanSave"):
                reached = True
                break
        if not reached or not call("SaveSlot", Slot=1).get("Ok"):
            return None, "cannot reach first saveable wait"
        base = json.loads((saves / "save01.json").read_text())
        vm = base.get("Vm")
        scene = base.get("Scene")
        if not isinstance(vm, dict) or not isinstance(scene, dict):
            return None, "base save missing Vm/Scene"
        vm["Program"] = file_name
        vm["Pc"] = index
        vm["Calls"] = []
        vm["UserCalls"] = []
        vm["ExprStack"] = []
        vm["Registers"] = [0, 0, 0, 0]
        vm["Vars"] = {file_name: {}}
        scene["Choices"] = []
        return base, ""
    finally:
        lib.nexas_game_destroy(g)


def check_engine_yield(lib, game, crafted):
    """The VM/runner yield for 0x02c stays WaitKind::Time (1), ms 0; Game applies the resume."""
    with tempfile.TemporaryDirectory() as tmp:
        saves = Path(tmp)
        e = lib.nexas_engine_create()
        try:
            def call(op, **kw):
                return json.loads(lib.nexas_engine_call(e, json.dumps(dict(Op=op, **kw)).encode()))

            if not call("Open", GameDir=str(game), SaveDir=str(saves)).get("Ok"):
                raise Fail("engine open failed")
            if not call("Restore", Save=crafted).get("Ok"):
                raise Fail("engine restore of crafted temp save failed")
            wait = call("Run")
            if wait.get("Kind") != 1 or wait.get("Ms") != 0:
                raise Fail(f"unexpected VM yield kind={wait.get('Kind')} ms={wait.get('Ms')} (expected Time 0)")
        finally:
            lib.nexas_engine_destroy(e)


def run_site(lib, game, site, crafted):
    """Load the crafted temp save, execute 0x02c, and check no-input continuation + saving."""
    file_name, _, index = site
    with tempfile.TemporaryDirectory() as tmp:
        saves = Path(tmp)
        g = lib.nexas_game_create()
        try:
            def call(op, **kw):
                return json.loads(lib.nexas_game_call(g, json.dumps(dict(Op=op, **kw)).encode()))

            if lib.nexas_game_open(g, str(game).encode(), str(saves).encode(),
                                   str(saves / "settings.json").encode()) != 0:
                raise Fail("game open failed for crafted save")
            c = json.loads(json.dumps(crafted))
            (saves / "save02.json").write_text(json.dumps(c))
            if not call("LoadSlot", Slot=2).get("Ok"):
                raise Fail("LoadSlot(2) of crafted temp save failed")

            autosave_path = saves / "save100.json"
            clicks = 0
            while not autosave_path.exists() and clicks < 6:
                click(lib, g)
                clicks += 1
            if not autosave_path.exists():
                raise Fail("0x02c did not write autosave slot 100")
            at_stop = call("State")
            if at_stop.get("CanSave") or at_stop.get("Auto") or at_stop.get("Skip"):
                raise Fail("0x02c did not stop as the expected normal-mode Time 0 yield")
            if not call("SaveInfo", Slot=AUTOSAVE_SLOT):
                raise Fail("autosave slot 100 has no metadata")

            auto = json.loads(autosave_path.read_text())
            auto_vm = auto.get("Vm", {})
            if auto_vm.get("Program") != file_name or auto_vm.get("Pc") != index + 1:
                raise Fail("autosave slot 100 is not the 0x02c yield state")
            if not isinstance(auto.get("Scene"), dict):
                raise Fail("autosave slot 100 lacks scene state")

            # No further input: the fixed Game resumes on its own and reaches the next saveable wait.
            for _ in range(RESUME_FRAMES):
                lib.nexas_game_step(g, 16)
            resumed = call("State")
            if not resumed.get("CanSave"):
                raise Fail("did not continue without input after autosave (invisible click wait)")

            # Ordinary saving/loading after the resumed wait still works.
            if not call("SaveSlot", Slot=3).get("Ok"):
                raise Fail("manual save after resumed wait failed")
            if not call("SaveInfo", Slot=3):
                raise Fail("manual save slot 3 has no metadata")
            if not call("LoadSlot", Slot=3).get("Ok"):
                raise Fail("loading saved slot 3 failed")
            before_click = json.loads((saves / "save03.json").read_text())
            for _ in range(60):
                lib.nexas_game_step(g, 16)
            if not call("State").get("CanSave") or not call("SaveSlot", Slot=4).get("Ok"):
                raise Fail("ordinary click wait did not stay saveable without input")
            after_click = json.loads((saves / "save04.json").read_text())
            if (after_click.get("Vm", {}).get("Pc"), after_click.get("Vm", {}).get("Program")) != \
               (before_click.get("Vm", {}).get("Pc"), before_click.get("Vm", {}).get("Program")):
                raise Fail("ordinary click wait advanced without input")
            if not call("LoadSlot", Slot=AUTOSAVE_SLOT).get("Ok"):
                raise Fail("loading autosave slot 100 failed")
            return {"clicks": clicks, "resume_frames": RESUME_FRAMES, "resumed": True,
                    "saving": True, "click_wait": True}
        finally:
            lib.nexas_game_destroy(g)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("game", type=Path)
    parser.add_argument("--build", type=Path, default=Path(__file__).resolve().parents[1] / "build/core")
    args = parser.parse_args()
    game = args.game.resolve()
    build = args.build.resolve()
    tools = build / "nexas_tools"
    if not tools.is_file() or not (build / "libnexas_core.dylib").is_file():
        raise SystemExit("autosave test failed: missing build tools/library")
    try:
        sites = find_02c_sites(tools, game)
        lib = load_lib(build)
        last = ""
        for site in sites:
            with tempfile.TemporaryDirectory() as tmp:
                saves = Path(tmp)
                crafted, err = make_crafted_save(lib, game, site, saves)
            if crafted is None:
                last = err
                continue
            check_engine_yield(lib, game, crafted)
            stats = run_site(lib, game, site, crafted)
            print(f"autosave-yield checks (gate-bypass temp save at real 0x02c op; shipped 0x02c reach 0/70): "
                  f"0x02c site 1/{len(sites)}, clicks_to_yield {stats['clicks']}, "
                  f"autosave slot {AUTOSAVE_SLOT} written, resumed_without_input in <= {stats['resume_frames']} frames, "
                  f"manual save/load ok, ordinary click wait intact, engine yield Time 0 ok")
            return 0
        raise Fail(f"no usable 0x02c site (last: {last})")
    except Fail as e:
        raise SystemExit(f"autosave-yield regression FAILED: {e}") from None
    except Exception as e:
        # Never echo generic exception text: it can contain script names or temp paths.
        raise SystemExit(f"autosave-yield regression FAILED: unexpected {type(e).__name__}") from None


if __name__ == "__main__":
    raise SystemExit(main())
