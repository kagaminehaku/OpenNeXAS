"""Spoiler-free live disk checks for BALDR SKY immediate global persistence.

Each case owns fresh temporary save and log directories. Raw game text, script names,
function names and debug-log lines are never printed.
"""
import argparse
import ctypes as ct
import json
import re
import resource
import signal
import subprocess
import tempfile
from pathlib import Path


BUILD = Path(__file__).resolve().parents[1] / "build/core"
GAME = None


def setup_lib():
    lib = ct.CDLL(str(BUILD / "libnexas_core.dylib"))
    lib.nexas_game_create.restype = ct.c_void_p
    lib.nexas_game_destroy.argtypes = [ct.c_void_p]
    lib.nexas_game_open.argtypes = [ct.c_void_p, ct.c_char_p, ct.c_char_p, ct.c_char_p]
    lib.nexas_game_open.restype = ct.c_int32
    lib.nexas_game_step.argtypes = [ct.c_void_p, ct.c_int32]
    lib.nexas_game_step.restype = ct.c_int32
    lib.nexas_game_call.argtypes = [ct.c_void_p, ct.c_char_p]
    lib.nexas_game_call.restype = ct.c_char_p
    lib.nexas_game_pointer.argtypes = [ct.c_void_p, ct.c_int32, ct.c_float, ct.c_float, ct.c_int32]
    lib.nexas_game_events.argtypes = [ct.c_void_p]
    lib.nexas_game_events.restype = ct.c_char_p
    return lib


def gcall(game, op, **kwargs):
    raw = LIB.nexas_game_call(game, json.dumps(dict(Op=op, **kwargs)).encode())
    return json.loads(raw.decode()) if raw else {}


def scenes(build, game):
    out = subprocess.check_output(
        [str(build / "nexas_tools"), "scenes", str(game)], text=True, stderr=subprocess.DEVNULL
    )
    return [row.split("\t") for row in out.splitlines() if len(row.split("\t")) >= 3]


def calls_by_id(build, game, ident):
    out = subprocess.check_output(
        [str(build / "nexas_tools"), "calls", str(game), format(ident, "x"), "100000"],
        text=True, stderr=subprocess.DEVNULL,
    )
    rx = re.compile(r"^(.*) #(\d+) @(\d+): \(([^)]*)\)(.*)$")
    funcs = {}
    for line in out.splitlines():
        m = rx.match(line)
        if not m:
            continue
        file, fn, idx, args = m.group(1), int(m.group(2)), int(m.group(3)), m.group(4)
        funcs.setdefault((file, fn), []).append((idx, [a.strip() for a in args.split(",")] if args else []))
    return funcs


def scene_entry_for(build, game, ident, rows):
    """First scene entry whose first three-argument save call to ident is earliest."""
    pos = {(r[0], int(r[1])): i for i, r in enumerate(rows)}
    best = None
    for key, calls in calls_by_id(build, game, ident).items():
        if key not in pos:
            continue
        for idx, args in sorted(calls):
            if len(args) == 3 and re.fullmatch(r"-?\d+", args[2]) and int(args[2]) != 0:
                if best is None or (idx, pos[key]) < best:
                    best = (idx, pos[key])
                break
    if best is None:
        raise RuntimeError("no scene entry for " + format(ident, "x"))
    return rows[best[1]], best[1]


def direct_helper(build, game, rows, ident, argument_shapes):
    """Non-scene function with the earliest call matching one of the wanted argument counts."""
    scene_keys = {(r[0], int(r[1])) for r in rows}
    funcs = calls_by_id(build, game, ident)
    best = None
    for key, calls in funcs.items():
        if key in scene_keys:
            continue
        ordered = sorted(calls)
        if not ordered or not any(len(args) in argument_shapes for _, args in ordered):
            continue
        rank = (ordered[0][0], key[0], key[1])
        if best is None or rank < best[0]:
            best = (rank, key, ordered[0][1])
    if best is None:
        raise RuntimeError("no direct helper for " + format(ident, "x"))
    return best[1]


def parse_debug_calls(log_path):
    calls = []
    try:
        lines = Path(log_path).read_text(errors="replace").splitlines()
    except OSError:
        return calls
    for line in lines:
        if not line.startswith("C "):
            continue
        parts = line[2:].split()
        if not parts:
            continue
        try:
            ident = int(parts[0], 16)
            args = [int(x, 10) for x in parts[1:]]
        except ValueError:
            continue
        calls.append((ident, args))
    return calls


def set_log(game, path):
    gcall(game, "DebugLog", Path=str(path))


def open_game(lib, game, save, work):
    g = ct.c_void_p(lib.nexas_game_create())
    if lib.nexas_game_open(
        g, str(game).encode(), str(save).encode(), str((work / "settings.json")).encode()
    ):
        lib.nexas_game_destroy(g)
        raise RuntimeError("game open failed")
    return g


def drive_until_call(lib, game, name, fn, target, log_path, maxsteps, click_every):
    set_log(game, log_path)
    if not gcall(game, "StartScript", File=name, Function=fn).get("Ok"):
        return None
    for tick in range(maxsteps):
        if lib.nexas_game_step(game, 16):
            return None
        lib.nexas_game_events(game)
        if tick % click_every == click_every - 1:
            for action in (0, 1, 2):
                lib.nexas_game_pointer(game, action, ct.c_float(400), ct.c_float(300), 0)
        if tick < 3 or tick % 10 == 9:
            set_log(game, "")
            set_log(game, log_path)
            for ident, args in parse_debug_calls(log_path):
                if ident == target:
                    return {"tick": tick + 1, "id": ident, "args": args,
                            "live": bool(gcall(game, "Capture", AtChoice=False))}
    return None


def persisted_value(doc, ident, index):
    if ident == 0x160:
        return int(doc.get("Flags", {}).get(str(index), -999999))
    return int(doc.get("Lists", {}).get(str(ident), {}).get(str(index), -999999))


def read_global(path):
    data = Path(path).read_bytes()
    return json.loads(data.decode("utf-8"))


def snapshot(path):
    st = Path(path).stat()
    return (Path(path).read_bytes(), st.st_ino, st.st_mtime_ns)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("game", type=Path)
    parser.add_argument("--build", type=Path, default=BUILD)
    args = parser.parse_args()
    game = args.game.resolve()
    build = args.build.resolve()
    global LIB, GAME
    LIB = setup_lib()
    GAME = game
    failures = []
    passed = 0

    def report(label, ok, detail=""):
        nonlocal passed
        print(("PASS " if ok else "FAIL ") + label + ((" " + detail) if detail else ""))
        if ok:
            passed += 1
        else:
            failures.append(label)

    rows = scenes(build, game)
    entries = {}
    for ident in (0x162, 0x164, 0x166):
        _row, idx = scene_entry_for(build, game, ident, rows)
        entries[ident] = (idx, rows[idx][0], int(rows[idx][1]))
    helper_flag = direct_helper(build, game, rows, 0x160, {3})
    helper_missing = direct_helper(build, game, rows, 0x160, {1})
    cases = [
        ("0x160 immediate disk write", 0x160, helper_flag[0], helper_flag[1], 400, 30),
        ("0x162 immediate disk write", 0x162, entries[0x162][1], entries[0x162][2], 300, 30),
        ("0x164 immediate disk write", 0x164, entries[0x164][1], entries[0x164][2], 3000, 10),
        ("0x166 immediate disk write", 0x166, entries[0x166][1], entries[0x166][2], 2500, 10),
    ]

    for label, ident, name, fn, maxsteps, click_every in cases:
        with tempfile.TemporaryDirectory(prefix="baldr-global-") as td:
            root = Path(td)
            save, work = root / "save", root / "work"
            save.mkdir(); work.mkdir()
            log = work / "calls.log"
            g = open_game(LIB, game, save, work)
            try:
                hit = drive_until_call(LIB, g, name, fn, ident, log, maxsteps, click_every)
                global_path = save / "global.json"
                ok = False
                if hit and hit["live"] and len(hit["args"]) >= 3 and hit["args"][2] != 0:
                    if global_path.exists():
                        doc = read_global(global_path)
                        ok = persisted_value(doc, ident, hit["args"][0]) == hit["args"][1]
                report(label, ok)
            finally:
                LIB.nexas_game_destroy(g)

    # Changed-value gate: replaying the same unlock with the same value must not rewrite.
    with tempfile.TemporaryDirectory(prefix="baldr-global-") as td:
        root = Path(td)
        save, work = root / "save", root / "work"
        save.mkdir(); work.mkdir()
        ident = 0x162
        name, fn = entries[ident][1], entries[ident][2]
        g = open_game(LIB, game, save, work)
        try:
            first = drive_until_call(LIB, g, name, fn, ident, work / "one.log", 300, 30)
            global_path = save / "global.json"
            before = snapshot(global_path) if first and global_path.exists() else None
            second = drive_until_call(LIB, g, name, fn, ident, work / "two.log", 300, 30)
            after = snapshot(global_path) if second and global_path.exists() else None
            report("0x162 unchanged value keeps disk file", before is not None and after == before)
        finally:
            LIB.nexas_game_destroy(g)

    # Missing arguments: one-argument 0x160 call must not write or invoke persistence.
    with tempfile.TemporaryDirectory(prefix="baldr-global-") as td:
        root = Path(td)
        save, work = root / "save", root / "work"
        save.mkdir(); work.mkdir()
        g = open_game(LIB, game, save, work)
        try:
            hit = drive_until_call(LIB, g, helper_missing[0], helper_missing[1], 0x160,
                                   work / "calls.log", 200, 30)
            ok = bool(hit and len(hit["args"]) == 1 and hit["live"] and not (save / "global.json").exists())
            report("0x160 missing arguments no write", ok)
        finally:
            LIB.nexas_game_destroy(g)

    # A forced write failure must leave the previous global file intact and leave no temp file;
    # a later changed callback in the same open engine must still persist normally.
    with tempfile.TemporaryDirectory(prefix="baldr-global-") as td:
        root = Path(td)
        save, work, work2 = root / "save", root / "work", root / "work2"
        save.mkdir(); work.mkdir(); work2.mkdir()
        g = open_game(LIB, game, save, work)
        try:
            seed = drive_until_call(LIB, g, entries[0x162][1], entries[0x162][2], 0x162,
                                    work / "seed.log", 300, 30)
        finally:
            LIB.nexas_game_destroy(g)
        global_path = save / "global.json"
        prior = snapshot(global_path) if seed and global_path.exists() else None
        g2 = open_game(LIB, game, save, work2)
        try:
            started = bool(gcall(g2, "StartScript", File=rows[141][0], Function=int(rows[141][1])).get("Ok"))
            limits = resource.getrlimit(resource.RLIMIT_FSIZE)
            old_handler = signal.signal(signal.SIGXFSZ, signal.SIG_IGN)
            try:
                resource.setrlimit(resource.RLIMIT_FSIZE, (1, limits[1]))
                for tick in range(400):
                    LIB.nexas_game_step(g2, 16)
                    LIB.nexas_game_events(g2)
                    if tick % 30 == 29:
                        for action in (0, 1, 2):
                            LIB.nexas_game_pointer(g2, action, ct.c_float(400), ct.c_float(300), 0)
            finally:
                resource.setrlimit(resource.RLIMIT_FSIZE, limits)
                signal.signal(signal.SIGXFSZ, old_handler)
            after_fail = snapshot(global_path) if global_path.exists() else None
            remnants = [p for p in save.iterdir() if p.name.startswith(".nexas-write-")]
            report("failed global write preserves previous file",
                   prior is not None and started and after_fail == prior and not remnants)
            recover = drive_until_call(LIB, g2, helper_flag[0], helper_flag[1], 0x160,
                                       work2 / "recover.log", 400, 30)
            ok = False
            if recover and len(recover["args"]) >= 3 and recover["args"][2] != 0 and global_path.exists():
                doc = read_global(global_path)
                ok = persisted_value(doc, 0x160, recover["args"][0]) == recover["args"][1]
            report("callback recovers after failed write", ok)
        finally:
            LIB.nexas_game_destroy(g2)

    # New engine/save directory after closing the first: only the second directory is written.
    with tempfile.TemporaryDirectory(prefix="baldr-global-a-") as tda, \
         tempfile.TemporaryDirectory(prefix="baldr-global-b-") as tdb:
        ra, rb = Path(tda), Path(tdb)
        sa, wa, sb, wb = ra / "save", ra / "work", rb / "save", rb / "work"
        for p in (sa, wa, sb, wb):
            p.mkdir()
        ga = open_game(LIB, game, sa, wa)
        try:
            ha = drive_until_call(LIB, ga, entries[0x162][1], entries[0x162][2], 0x162,
                                  wa / "calls.log", 300, 30)
        finally:
            LIB.nexas_game_destroy(ga)
        a_path = sa / "global.json"
        a_before = snapshot(a_path) if a_path.exists() else None
        gb = open_game(LIB, game, sb, wb)
        try:
            hb = drive_until_call(LIB, gb, helper_flag[0], helper_flag[1], 0x160,
                                  wb / "calls.log", 400, 30)
            b_path = sb / "global.json"
            b_doc = read_global(b_path) if b_path.exists() else None
            b_ok = bool(ha and hb and b_doc and
                        persisted_value(b_doc, 0x160, hb["args"][0]) == hb["args"][1])
            a_after = snapshot(a_path) if a_path.exists() else None
            report("reopen writes only the current save directory", b_ok and a_before is not None and a_after == a_before)
        finally:
            LIB.nexas_game_destroy(gb)
    print(f"summary: {passed} passed, {len(failures)} failed")
    if failures:
        raise SystemExit(1)


if __name__ == "__main__":
    main()
