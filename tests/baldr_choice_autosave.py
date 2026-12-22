#!/usr/bin/env python3
"""BALDR SKY choice-autosave regression on the normal title route.

Uses fresh temporary save/settings directories only. It advances from the title
with normal input until the first shipped builtin 0x1a4 (choice-autosave gate),
then checks slot 100, manual-save control, and save/load after restart.
The disabled control turns setting 650 OFF through the real Config screen
(keyboard navigation to row 651), checks settings.json persisted it, then
uses the same normal route. Only builtin IDs, counts, booleans and slot
numbers are printed.
"""
import argparse
import ctypes as ct
import hashlib
import json
import tempfile
from pathlib import Path

AUTOSAVE_SLOT = 100
MANUAL_SLOT = 1
GATE_ID = 0x1A4
SAVE_POINT_ID = 0x02C
SETTING_KEY = 650
MAX_TAPS = 2000


class Fail(Exception):
    pass


class Lib:
    def __init__(self, build):
        self.lib = ct.CDLL(str(build / "libnexas_core.dylib"))
        l = self.lib
        l.nexas_game_create.argtypes = []
        l.nexas_game_create.restype = ct.c_void_p
        l.nexas_game_destroy.argtypes = [ct.c_void_p]
        l.nexas_game_open.argtypes = [ct.c_void_p, ct.c_char_p, ct.c_char_p, ct.c_char_p]
        l.nexas_game_open.restype = ct.c_int32
        l.nexas_game_step.argtypes = [ct.c_void_p, ct.c_int32]
        l.nexas_game_step.restype = ct.c_int32
        l.nexas_game_pointer.argtypes = [ct.c_void_p, ct.c_int32, ct.c_float, ct.c_float, ct.c_int32]
        l.nexas_game_key.argtypes = [ct.c_void_p, ct.c_char_p, ct.c_int32]
        l.nexas_game_call.argtypes = [ct.c_void_p, ct.c_char_p]
        l.nexas_game_call.restype = ct.c_char_p

    def call(self, g, op, **kw):
        raw = self.lib.nexas_game_call(g, json.dumps(dict(Op=op, **kw)).encode("utf-8"))
        return json.loads(raw.decode("utf-8")) if raw else {}

    def pointer(self, g, typ, x, y, button=0):
        self.lib.nexas_game_pointer(g, typ, float(x), float(y), int(button))

    def key(self, g, name, down):
        self.lib.nexas_game_key(g, name.encode("utf-8"), 1 if down else 0)

    def step(self, g, frames=1):
        for _ in range(frames):
            self.lib.nexas_game_step(g, 16)


def read_builtin_ids(path, offset):
    if not path.exists():
        return [], offset
    data = path.read_bytes()
    chunk = data[offset:]
    ids = []
    for line in chunk.decode("utf-8", "replace").splitlines():
        if line.startswith("C "):
            try:
                ids.append(int(line.split()[1], 16))
            except (IndexError, ValueError):
                pass
    return ids, len(data)


def open_game(lib, g, game, save_dir, settings_path):
    rc = lib.lib.nexas_game_open(g, str(game).encode("utf-8"), str(save_dir).encode("utf-8"),
                                 str(settings_path).encode("utf-8"))
    if int(rc) != 0:
        raise Fail("game open")


def wait_title_ready(lib, g):
    next_click = 0
    next_check = 0
    for ms in range(0, 60000, 16):
        lib.step(g, 1)
        if ms >= next_click:
            next_click = ms + 500
            for typ in (0, 1, 2):
                lib.pointer(g, typ, 400.0, 235.0, 0)
        if ms >= next_check:
            next_check = ms + 250
            st = lib.call(g, "State")
            cap = lib.call(g, "Capture", AtChoice=False)
            hist = lib.call(g, "History")
            scene = cap.get("Scene") if isinstance(cap, dict) else None
            if (st.get("CanSave") and cap.get("Summary") and isinstance(hist, list) and hist
                    and isinstance(scene, dict) and scene.get("WindowVisible")):
                return True
    return False


def observe(lib, g):
    st = lib.call(g, "State")
    fr = lib.call(g, "Frame", Skipping=False, BgmPlaying=True)
    msg = fr.get("Message") if isinstance(fr.get("Message"), dict) else {}
    text = msg.get("Text") if isinstance(msg.get("Text"), str) else ""
    choices = tuple(c.get("Value") for c in (fr.get("Choices") or []) if isinstance(c, dict))
    buttons = tuple(fr.get("Buttons") or [])
    return (
        bool(st.get("Open")), bool(st.get("CanSave")), bool(st.get("Auto")), bool(st.get("Skip")),
        bool(fr.get("Ended")), fr.get("BackgroundRow"), bool(fr.get("WindowVisible")),
        fr.get("HistoryCount"), bool(fr.get("MessageWasRead")),
        choices, buttons, int(hashlib.sha1(text.encode("utf-8")).hexdigest()[:8], 16),
    )


def tap_return(lib, g):
    lib.key(g, "Return", True)
    lib.step(g, 3)
    lib.key(g, "Return", False)
    lib.step(g, 3)


def loaded_progress(lib, g):
    start = observe(lib, g)
    if start[4]:  # already Ended
        return False
    moved = False
    for _ in range(12):
        tap_return(lib, g)
        sig = observe(lib, g)
        if sig[4]:  # reject unexpected end after load
            return False
        if sig[5:12] != start[5:12]:  # background/window/history/message/choices/buttons changed
            moved = True
    return moved


def toggle_choice_autosave_off(lib, g, settings_path):
    if not (lib.call(g, "OpenScreen", Screen="Config") or {}).get("Ok"):
        return False
    lib.step(g, 40)
    for _ in range(63):
        lib.key(g, "Down", True)
        lib.step(g, 2)
        lib.key(g, "Down", False)
        lib.step(g, 2)
    lib.key(g, "Return", True)
    lib.step(g, 2)
    lib.key(g, "Return", False)
    lib.step(g, 5)
    lib.key(g, "Escape", True)
    lib.step(g, 2)
    lib.key(g, "Escape", False)
    lib.step(g, 60)
    lib.call(g, "SaveSettings")
    try:
        data = json.loads(settings_path.read_text(encoding="utf-8"))
        return (data.get("Options") or {}).get(str(SETTING_KEY)) == 1
    except Exception:
        return False


def run_trial(lib, game, disabled):
    with tempfile.TemporaryDirectory(prefix="baldr_choice_autosave_") as tmp:
        root = Path(tmp)
        save_dir = root / "save"
        save_dir.mkdir()
        settings_path = root / "settings.json"
        log_path = root / "debug.log"
        g = ct.c_void_p(lib.lib.nexas_game_create())
        out = dict(disabled=disabled, ready=False, ui_persisted=False, gate_seen=False, taps=0,
                   gate_calls=0, savepoint_calls=0, slot100=False, slot100_file=False,
                   manual_ok=False, restart_info=False, restart_load=False, restart_continue=False)
        try:
            open_game(lib, g, game, save_dir, settings_path)
            lib.call(g, "DebugLog", Path=str(log_path))
            out["ready"] = wait_title_ready(lib, g)
            if not out["ready"]:
                return out
            new, offset = read_builtin_ids(log_path, 0)
            out["gate_calls"] += new.count(GATE_ID)
            out["savepoint_calls"] += new.count(SAVE_POINT_ID)
            if disabled:
                out["ui_persisted"] = toggle_choice_autosave_off(lib, g, settings_path)
                new, offset = read_builtin_ids(log_path, offset)
                out["gate_calls"] += new.count(GATE_ID)
                out["savepoint_calls"] += new.count(SAVE_POINT_ID)
            for tap in range(MAX_TAPS):
                tap_return(lib, g)
                new, offset = read_builtin_ids(log_path, offset)
                out["gate_calls"] += new.count(GATE_ID)
                out["savepoint_calls"] += new.count(SAVE_POINT_ID)
                if GATE_ID in new:
                    out["gate_seen"] = True
                    out["taps"] = tap + 1
                    break
                fr = lib.call(g, "Frame", Skipping=False, BgmPlaying=True)
                if fr.get("Choices") and lib.call(g, "State").get("CanSave"):
                    return out
            if not out["gate_seen"]:
                return out
            lib.step(g, 2)
            new, offset = read_builtin_ids(log_path, offset)
            out["savepoint_calls"] += new.count(SAVE_POINT_ID)
            out["slot100"] = bool(lib.call(g, "SaveInfo", Slot=AUTOSAVE_SLOT))
            out["slot100_file"] = (save_dir / "save100.json").is_file()
            out["manual_ok"] = bool((lib.call(g, "SaveSlot", Slot=MANUAL_SLOT) or {}).get("Ok"))
        finally:
            lib.lib.nexas_game_destroy(g)
        g2 = ct.c_void_p(lib.lib.nexas_game_create())
        try:
            open_game(lib, g2, game, save_dir, settings_path)
            out["restart_info"] = bool(lib.call(g2, "SaveInfo", Slot=AUTOSAVE_SLOT))
            if out["restart_info"]:
                out["restart_load"] = bool((lib.call(g2, "LoadSlot", Slot=AUTOSAVE_SLOT) or {}).get("Ok"))
                if out["restart_load"]:
                    reached_wait = False
                    for _ in range(120):
                        lib.step(g2, 1)
                        fr = lib.call(g2, "Frame", Skipping=False, BgmPlaying=True)
                        if fr.get("Ended"):
                            break
                        if lib.call(g2, "State").get("CanSave"):
                            reached_wait = True
                            break
                    if reached_wait:
                        out["restart_continue"] = loaded_progress(lib, g2)
        finally:
            lib.lib.nexas_game_destroy(g2)
        return out


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("game", type=Path)
    parser.add_argument("--build", type=Path, default=Path(__file__).resolve().parents[1] / "build/core")
    args = parser.parse_args()
    game = args.game.resolve()
    build = args.build.resolve()
    if not (build / "libnexas_core.dylib").is_file():
        print("choice-autosave FAILED: missing core library")
        return 2
    try:
        lib = Lib(build)
        on = run_trial(lib, game, disabled=False)
        off = run_trial(lib, game, disabled=True)
    except Fail:
        print("choice-autosave FAILED: setup")
        return 2
    except Exception:
        print("choice-autosave FAILED: unexpected error")
        return 2
    def show(label, r):
        keys = ("ready", "ui_persisted", "gate_seen", "taps", "gate_calls", "savepoint_calls",
                "slot100", "slot100_file", "manual_ok", "restart_info", "restart_load",
                "restart_continue")
        print(f"{label}: " + " ".join(f"{k}={int(bool(r[k])) if k not in ('taps','gate_calls','savepoint_calls') else r[k]}" for k in keys))
    show("default", on)
    show("disabled", off)
    checks = {
        "default_ready": on["ready"],
        "default_gate": on["gate_seen"],
        "default_savepoint": on["savepoint_calls"] >= 1,
        "default_slot100": on["slot100"] and on["slot100_file"],
        "default_manual": on["manual_ok"],
        "default_restart_info": on["restart_info"],
        "default_restart_load": on["restart_load"],
        "default_restart_continue": on["restart_continue"],
        "disabled_ready": off["ready"],
        "disabled_ui_persisted": off["ui_persisted"],
        "disabled_gate": off["gate_seen"],
        "disabled_no_savepoint": off["savepoint_calls"] == 0,
        "disabled_no_slot100": not off["slot100"] and not off["slot100_file"],
        "disabled_manual": off["manual_ok"],
        "disabled_restart_absent": not off["restart_info"],
    }
    failed = [k for k, v in checks.items() if not v]
    print("checks=" + ",".join(f"{k}:{int(bool(v))}" for k, v in checks.items()))
    if failed:
        print(f"choice-autosave FAILED: {len(failed)} checks")
        return 1
    print("choice-autosave PASS")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
