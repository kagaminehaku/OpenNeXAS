#!/usr/bin/env python3
"""BALDR SKY save/load jump-tab regression test.

Drives the real player headlessly with a fresh temporary save/settings directory.
Output is spoiler-free: only aggregate counts, coordinates and sanitized failure codes.
"""
import ctypes as ct
import hashlib
import json
import os
from pathlib import Path
import sys
import tempfile

TAB_X = [2, 82, 162, 242, 322, 530, 610, 690]
TAB_Y = 543
TAB_W = 79
TAB_H = 25
CENTER_Y = TAB_Y + TAB_H / 2.0


class DrawItem(ct.Structure):
    _fields_ = [
        ("kind", ct.c_int32), ("texture", ct.c_int32), ("length", ct.c_int32), ("flags", ct.c_int32),
        ("sx", ct.c_float), ("sy", ct.c_float), ("sw", ct.c_float), ("sh", ct.c_float),
        ("x", ct.c_float), ("y", ct.c_float), ("w", ct.c_float), ("h", ct.c_float),
        ("opacity", ct.c_float), ("angle", ct.c_float), ("ox", ct.c_float), ("oy", ct.c_float),
        ("color", ct.c_uint32), ("color2", ct.c_uint32), ("color3", ct.c_uint32),
        ("outline", ct.c_float),
        ("clip_x", ct.c_float), ("clip_y", ct.c_float), ("clip_w", ct.c_float), ("clip_h", ct.c_float),
        ("aux", ct.c_int32), ("aux2", ct.c_int32),
        ("quad", ct.c_float * 8),
    ]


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
        l.nexas_game_call.argtypes = [ct.c_void_p, ct.c_char_p]
        l.nexas_game_call.restype = ct.c_char_p
        l.nexas_game_draw.argtypes = [
            ct.c_void_p, ct.POINTER(ct.POINTER(DrawItem)), ct.POINTER(ct.c_char_p), ct.POINTER(ct.c_int32)
        ]
        l.nexas_game_draw.restype = ct.c_int32

    def call(self, g, op, **kw):
        raw = self.lib.nexas_game_call(g, json.dumps(dict(Op=op, **kw)).encode("utf-8"))
        if not raw:
            return {}
        try:
            return json.loads(raw.decode("utf-8"))
        except Exception:
            return {}

    def step(self, g, n=1):
        for _ in range(n):
            self.lib.nexas_game_step(g, 16)

    def pointer(self, g, typ, x, y, button=0):
        self.lib.nexas_game_pointer(g, typ, float(x), float(y), int(button))

    def click(self, g, x, y, button=0):
        self.pointer(g, 0, x, y, button)
        self.step(g, 1)
        self.pointer(g, 1, x, y, button)
        self.step(g, 1)
        self.pointer(g, 2, x, y, button)
        self.step(g, 2)

    def draw(self, g):
        items = ct.POINTER(DrawItem)()
        strings = ct.c_char_p()
        ssize = ct.c_int32()
        n = self.lib.nexas_game_draw(g, ct.byref(items), ct.byref(strings), ct.byref(ssize))
        out = []
        if n > 0:
            for i in range(n):
                it = items[i]
                out.append((int(it.kind), float(it.x), float(it.y), float(it.w), float(it.h)))
        return out


def tab_sprite_counts(items):
    counts = [0] * 8
    for k in range(8):
        x0, y0 = TAB_X[k], TAB_Y
        x1, y1 = x0 + TAB_W, y0 + TAB_H
        for kind, x, y, w, h in items:
            if kind != 0:
                continue
            if x >= x0 - 0.5 and y >= y0 - 0.5 and x + w <= x1 + 0.5 and y + h <= y1 + 0.5:
                counts[k] += 1
    return counts


def snapshot_files(root):
    sig = {}
    for base, _dirs, files in os.walk(root):
        for name in files:
            if name == "settings.json":
                continue
            path = os.path.join(base, name)
            rel = os.path.relpath(path, root)
            with open(path, "rb") as f:
                sig[rel] = hashlib.sha256(f.read()).hexdigest()
    return sig


def main():
    if len(sys.argv) < 2:
        print("usage: baldr_save_tabs.py <game folder> [--build <core build folder>]")
        return 2
    game = Path(sys.argv[1]).resolve()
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
        build = Path(__file__).resolve().parents[1] / build
    if not (build / "libnexas_core.dylib").exists():
        print(json.dumps({"ok": False, "failures": ["missing_library"]}))
        return 2

    lib = Lib(build)
    failures = []
    out = {
        "ok": False,
        "failures": failures,
        "ready_ms": -1,
        "saved": 0,
        "draw_items": 0,
        "tab_sprites": [0] * 8,
        "jump_expected": [24, 49, 74, 0],
        "jump_scroll": [],
        "boundary_expected": [49, 74, 0, 24],
        "boundary_scroll": [],
        "gate_before": None,
        "gate_after": None,
        "slots_unchanged": False,
    }

    with tempfile.TemporaryDirectory(prefix="baldr_save_tabs_") as tmp:
        save_dir = Path(tmp) / "game"
        save_dir.mkdir(parents=True, exist_ok=True)
        settings_path = save_dir / "settings.json"
        g = ct.c_void_p(lib.lib.nexas_game_create())
        try:
            rc = lib.lib.nexas_game_open(
                g, str(game).encode("utf-8"), str(save_dir).encode("utf-8"), str(settings_path).encode("utf-8")
            )
            if rc != 0:
                failures.append("open")
                return finish(out)

            # Advance to a save-able story state using the fixed title start button.
            ready = False
            next_click = 0
            next_check = 0
            for ms in range(0, 30000, 16):
                lib.step(g, 1)
                if ms >= next_click:
                    next_click = ms + 500
                    for typ in (0, 1, 2):
                        lib.pointer(g, typ, 400.0, 235.0, 0)
                if ms >= next_check:
                    next_check = ms + 250
                    st = lib.call(g, "State")
                    if st.get("CanSave"):
                        cap = lib.call(g, "Capture", AtChoice=False)
                        hist = lib.call(g, "History")
                        scene = cap.get("Scene", {}) if isinstance(cap, dict) else {}
                        if scene.get("WindowVisible") and cap.get("Summary") and isinstance(hist, list) and hist:
                            ready = True
                            out["ready_ms"] = ms
                            break
            if not ready:
                failures.append("ready")
                return finish(out)

            saved = 0
            for slot in (1, 25, 50, 75, 100):
                if (lib.call(g, "SaveSlot", Slot=slot) or {}).get("Ok"):
                    saved += 1
            out["saved"] = saved
            if saved != 5:
                failures.append("save_slots")

            def read_scroll():
                lib.call(g, "SaveSettings")
                try:
                    with open(settings_path, "r", encoding="utf-8") as f:
                        return int(json.load(f).get("SaveScroll", 0))
                except Exception:
                    return -1

            def open_screen(name):
                r = lib.call(g, "OpenScreen", Screen=name)
                lib.step(g, 30)
                return bool(r.get("Ok"))

            def close_read():
                lib.click(g, 300.0, 300.0, 1)
                lib.step(g, 45)
                return read_scroll()

            def click_center(k):
                lib.click(g, TAB_X[k] + TAB_W / 2.0, CENTER_Y, 0)
                lib.step(g, 4)

            def check_tab_draws(name):
                if not open_screen(name):
                    failures.append(f"open_{name.lower()}")
                    return [0] * 8
                lib.pointer(g, 0, 300.0, 20.0, 0)
                lib.step(g, 2)
                items = lib.draw(g)
                if name == "Load":
                    out["draw_items"] = len(items)
                counts = tab_sprite_counts(items)
                for k in range(4):
                    if counts[k] < 2:
                        failures.append(f"{name.lower()}_draw_{k}")
                for k in range(4, 8):
                    if counts[k] != 0:
                        failures.append(f"{name.lower()}_deferred_draw_{k}")
                close_read()
                return counts

            # Ensure settings.json exists before taking the save-folder snapshot.
            out["initial_scroll"] = read_scroll()
            info_before = {s: lib.call(g, "SaveInfo", Slot=s) for s in (1, 25, 50, 75, 100)}
            files_before = snapshot_files(tmp)

            # Draw counts in the tab band for both save and load screens.
            counts = check_tab_draws("Load")
            out["tab_sprites"] = counts
            save_counts = check_tab_draws("Save")
            out["save_tab_sprites"] = save_counts

            # Safe jump tabs: centers set absolute scroll positions.
            for k, expect in ((1, 24), (2, 49), (3, 74), (0, 0)):
                if not open_screen("Load"):
                    failures.append(f"open_jump_{k}")
                    out["jump_scroll"].append(-1)
                    continue
                click_center(k)
                got = close_read()
                out["jump_scroll"].append(got)
                if got != expect:
                    failures.append(f"jump_{k}")

            # The Save screen shares the same enabled jump hit areas.
            if open_screen("Save"):
                click_center(3)
                save_jump = close_read()
            else:
                save_jump = -1
            out["save_jump_scroll"] = save_jump
            if save_jump != 74:
                failures.append("save_jump")

            # Outside-boundary clicks around each enabled tab leave the current scroll unchanged.
            value_tab = {0: 0, 24: 1, 49: 2, 74: 3}
            for k, base in enumerate((49, 74, 0, 24)):
                if open_screen("Load"):
                    click_center(value_tab[base])
                    before = close_read()
                else:
                    before = -1
                bx = TAB_X[k]
                points = (
                    (bx - 1.0, CENTER_Y), (bx + TAB_W, CENTER_Y),
                    (bx + TAB_W / 2.0, TAB_Y - 1.0), (bx + TAB_W / 2.0, TAB_Y + TAB_H),
                )
                if open_screen("Load"):
                    for x, y in points:
                        lib.click(g, x, y, 0)
                        lib.step(g, 2)
                    after = close_read()
                else:
                    after = -2
                out["boundary_scroll"].append(after)
                if before != base or after != before:
                    failures.append(f"boundary_{k}")

            # AUTO and edit controls stay gated; gap clicks do nothing.
            if open_screen("Load"):
                click_center(1)
                before = close_read()
            else:
                before = -1
            if open_screen("Load"):
                for k in (4, 5, 6, 7):
                    click_center(k)
                lib.click(g, 450.0, CENTER_Y, 0)  # gap between jump and edit tabs
                lib.step(g, 2)
                after = close_read()
            else:
                after = -2
            out["gate_before"] = before
            out["gate_after"] = after
            if before != 24 or after != before:
                failures.append("deferred_action")

            info_after = {s: lib.call(g, "SaveInfo", Slot=s) for s in (1, 25, 50, 75, 100)}
            files_after = snapshot_files(tmp)
            out["slots_unchanged"] = info_before == info_after and files_before == files_after
            if not out["slots_unchanged"]:
                failures.append("slots_changed")
            out["ok"] = not failures
        except Exception as e:
            failures.append("error_" + type(e).__name__)
        finally:
            lib.lib.nexas_game_destroy(g)
    return finish(out)


def finish(out):
    print(json.dumps(out, sort_keys=True))
    return 0 if out.get("ok") else 1


if __name__ == "__main__":
    sys.exit(main())
