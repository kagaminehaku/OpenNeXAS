#!/usr/bin/env python3
"""BALDR SKY config voice-stop check (Steam row 753 / canonical 160) regression test.

Dive1 evidence (BaldrSky.exe): heads row 729 (kind 12, var [0x833c88], value 0;
stores at 0x5a0f6a/0x5a0f7f/0x5a0f8a), defaults routine 0x58d7e0 stores
[0x833c88]=1 at 0x58d958, CButton draw (vtable 0x702d2c slot 1, 0x5d1690) branches
on *var == head value at 0x5d1797, and the engine gate stops the voice iff the
variable is non-zero (cmp at 0x5c02a4). Row 729 is the only group-109 toggle
whose head value is 0, so fresh/reset (var=1) draws unchecked while the setting
is on. Neighbouring sound checks 749/750 (canonical 158/159, value 1, fresh
vars 0) draw unchecked too; this test compares the 15x15 checkbox sprite source
offsets (technical numbers only) among the three.

Drives the real player headlessly (ctypes via baldr_save_tabs.Lib) with a fresh
temporary save/settings directory: fresh state, one click on row 753, stored
option after closing, reopening with the saved option, then the reset tab +
confirmation. Output is spoiler-free: only aggregate codes, sprite source
offsets and option numbers.
"""
import argparse
import ctypes as ct
import json
from pathlib import Path
import sys
import tempfile

from baldr_save_tabs import DrawItem, Lib

# Checkboxes are 15x15 sprites at draw x=238; with the column scrolled to the
# Sound page their draw ys are 348 (row 749), 368 (row 750) and 458 (row 753).
CHECK_Y = {"749": 348, "750": 368, "753": 458}
TAB_SYSTEM = (41, 555)   # tab row 107 (X=2), centre of its 79-wide band
TAB_SOUND = (281, 555)   # tab row 110 (X=242)
TAB_RESET = (709, 568)   # tab row 112 (X=670); y=568 stays clear of scroll-0 controls
ROW753_CENTRE = (245, 465)


def signatures(lib, g):
    """Source x-offset of each sound-page checkbox sprite (kind 0 only)."""
    items = ct.POINTER(DrawItem)()
    strings = ct.c_char_p()
    ssize = ct.c_int32()
    n = lib.lib.nexas_game_draw(g, ct.byref(items), ct.byref(strings), ct.byref(ssize))
    out = {}
    if n > 0:
        sprites = [items[i] for i in range(n) if items[i].kind == 0]
        for name, y in CHECK_Y.items():
            cand = [it for it in sprites
                    if it.w == 15 and it.h == 15 and abs(it.x - 238) < 2 and abs(it.y - y) < 2]
            out[name] = round(cand[0].sx) if cand else -1
    else:
        out = {name: -1 for name in CHECK_Y}
    return out


def main():
    parser = argparse.ArgumentParser(description="BALDR SKY config row 753 check-state test")
    parser.add_argument("game", help="game folder")
    parser.add_argument("--build", default="build/core", help="core build folder")
    args = parser.parse_args()

    game = Path(args.game).resolve()
    build = Path(args.build)
    if not build.is_absolute():
        build = Path(__file__).resolve().parents[1] / build
    if not (build / "libnexas_core.dylib").exists():
        print(json.dumps({"ok": False, "failures": ["missing_library"]}))
        return 2

    lib = Lib(build)
    lib.lib.nexas_game_key.argtypes = [ct.c_void_p, ct.c_char_p, ct.c_int32]
    failures = []
    out = {
        "ok": False,
        "failures": failures,
        "fresh": {},
        "clicked": {},
        "opt160_after_click": "none",
        "saved": {},
        "after_reset": {},
        "opt160_after_reset": "none",
    }

    def to_sound(g):
        # First click activates the just-opened screen; second hits the tab.
        lib.click(g, *TAB_SOUND)
        lib.step(g, 10)
        lib.click(g, *TAB_SOUND)
        lib.step(g, 40)

    def read_opt160(g, path):
        lib.call(g, "SaveSettings")
        try:
            with open(path, "r", encoding="utf-8") as f:
                return (json.load(f).get("Options") or {}).get("160", "absent")
        except Exception:
            return "unreadable"

    def close_config(g):
        lib.click(g, 300.0, 300.0, 1)
        lib.step(g, 45)

    def missing(sig):
        return any(sig.get(name, -1) == -1 for name in CHECK_Y)

    with tempfile.TemporaryDirectory(prefix="baldr_voice_check_") as tmp:
        save_dir = Path(tmp) / "game"
        save_dir.mkdir(parents=True, exist_ok=True)
        settings_path = save_dir / "settings.json"
        g = ct.c_void_p(lib.lib.nexas_game_create())
        try:
            rc = lib.lib.nexas_game_open(
                g, str(game).encode("utf-8"), str(save_dir).encode("utf-8"),
                str(settings_path).encode("utf-8"))
            if rc != 0:
                failures.append("open")
                print(json.dumps(out, sort_keys=True))
                return 1

            lib.call(g, "OpenScreen", Screen="Config")
            lib.step(g, 40)
            to_sound(g)
            out["fresh"] = signatures(lib, g)
            # Fresh: vars are 749/750 = 0 (value 1 -> off) and 753 = 1 (value 0 -> off).
            if missing(out["fresh"]):
                failures.append("missing_fresh_sprite")
            elif not (out["fresh"]["749"] == out["fresh"]["750"] == out["fresh"]["753"]):
                failures.append("fresh_753_state")

            lib.click(g, *ROW753_CENTRE)
            lib.step(g, 10)
            out["clicked"] = signatures(lib, g)
            if missing(out["clicked"]):
                failures.append("missing_clicked_sprite")
            elif out["clicked"]["753"] == out["clicked"]["749"] or out["clicked"]["749"] != out["fresh"]["749"]:
                failures.append("clicked_753_state")

            close_config(g)
            out["opt160_after_click"] = read_opt160(g, settings_path)
            if out["opt160_after_click"] != 0:
                failures.append("stored_after_click")

            lib.call(g, "OpenScreen", Screen="Config")
            lib.step(g, 40)
            to_sound(g)
            out["saved"] = signatures(lib, g)
            # Saved 0 with head value 0 draws checked: same selected offset as
            # after the click, unlike 749/750 which stay off.
            if missing(out["saved"]):
                failures.append("missing_saved_sprite")
            elif out["saved"]["753"] == out["saved"]["749"] or out["saved"]["753"] != out["clicked"]["753"]:
                failures.append("saved_753_state")

            # Reset tab at scroll 0 (after the System tab), then confirm with Return.
            lib.click(g, *TAB_SYSTEM)
            lib.step(g, 10)
            lib.click(g, *TAB_SYSTEM)
            lib.step(g, 40)
            lib.click(g, *TAB_RESET)
            lib.step(g, 10)
            lib.click(g, *TAB_RESET)
            lib.step(g, 60)
            lib.lib.nexas_game_key(g, b"Return", 1)
            lib.step(g, 5)
            lib.lib.nexas_game_key(g, b"Return", 0)
            lib.step(g, 60)
            to_sound(g)
            out["after_reset"] = signatures(lib, g)
            if missing(out["after_reset"]):
                failures.append("missing_reset_sprite")
            elif not (out["after_reset"]["749"] == out["after_reset"]["750"] == out["after_reset"]["753"]):
                failures.append("reset_753_state")

            close_config(g)
            out["opt160_after_reset"] = read_opt160(g, settings_path)
            if out["opt160_after_reset"] != "absent":
                failures.append("stored_after_reset")

            out["ok"] = not failures
        except Exception as e:
            failures.append("error_" + type(e).__name__)
        finally:
            lib.lib.nexas_game_destroy(g)
    print(json.dumps(out, sort_keys=True))
    return 0 if out.get("ok") else 1


if __name__ == "__main__":
    sys.exit(main())
