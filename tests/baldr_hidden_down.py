#!/usr/bin/env python3
"""BALDR SKY hidden-window unbound Down regression test (counts/hashes only).

Drives the real player headlessly with fresh temporary save/settings
directories. Output is limited to failure codes, case booleans and aggregate
counts; no dialogue, names, script/game filenames or raw game output.

Expected exe behaviour (Dive1 BaldrSky.exe): the default pad table built at
0x58da49 puts physical Down (DIK 0xd0) on pad bit 4 (0x10). The control-bar
hide button (head 59, case at 0x614c18) sets sub-state 2; its handler at
0x5e9b33 restores only on mouse buttons or pad bits in 0xf00 (A/B/C/D) --
bit 0x10 neither restores nor advances (in-play advance requires
state & 0xc01, 0x5c00b6). Binding KeyA to Down puts it on bit 8 instead,
which does restore. The visible Down-to-advance shortcut is intentional
desktop behaviour and is retained.
"""
import argparse
import ctypes as ct
import json
import os
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from baldr_control_bar import Lib, button_center  # noqa: E402

SETTLE = 120  # 16 ms steps: let one line finish typing before each check


def open_game(lib, game, settings=None):
    tmp = tempfile.TemporaryDirectory(prefix="baldr_hidden_down_")
    save = Path(tmp.name) / "game"
    save.mkdir(parents=True, exist_ok=True)
    if settings is not None:
        (save / "settings.json").write_text(json.dumps(settings), encoding="utf-8")
    g = ct.c_void_p(lib.lib.nexas_game_create())
    rc = lib.lib.nexas_game_open(
        g, str(game).encode("utf-8"), str(save).encode("utf-8"),
        str(save / "settings.json").encode("utf-8"))
    if rc != 0:
        raise RuntimeError("open")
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
            if lib.state(g).get("CanSave") and lib.history_len(g) > 0 and lib.capture_state(g):
                ready = True
                break
    if not ready:
        raise RuntimeError("ready")
    lib.step(g, SETTLE)
    return tmp, g


def snap(lib, g):
    return (lib.history_len(g), lib.capture_state(g), len(lib.draw_items(g)))


def move(lib, g, x, y):
    lib.pointer(g, 0, x, y, 0)
    lib.step(g, 12)


def hide_via_bar(lib, g):
    cx, cy = button_center(1)
    move(lib, g, cx, cy)
    lib.click(g, cx, cy, 0)
    lib.step(g, 3)


def main():
    parser = argparse.ArgumentParser(description="BALDR SKY hidden-window Down regression")
    parser.add_argument("game", help="game folder")
    parser.add_argument("--build", default="build/core", help="core build folder")
    args = parser.parse_args()

    game = Path(args.game).resolve()
    repo = Path(__file__).resolve().parents[1]
    build = Path(args.build)
    if not build.is_absolute():
        build = repo / build
    if not (build / "libnexas_core.dylib").exists():
        print(json.dumps({"ok": False, "failures": ["missing_library"]}))
        return 2

    lib = Lib(build)
    failures = []
    cases = {}
    out = {"ok": False, "failures": failures, "cases": cases}

    def check(name, ok):
        cases[name] = bool(ok)
        if not ok and name not in failures:
            failures.append(name)

    saved_stderr = os.dup(2)
    devnull = os.open(os.devnull, os.O_WRONLY)
    os.dup2(devnull, 2)
    try:
        # Session A: default bindings (KeyA = Z). Unbound Down while hidden
        # must neither advance nor restore; Space restores, then advances.
        tmp, g = open_game(lib, game)
        try:
            h0, c0, d0 = snap(lib, g)
            lib.tap(g, "Down")
            lib.step(g, SETTLE)
            h1, c1, d1 = snap(lib, g)
            check("visible_down_advances", h1 == h0 + 1)

            hide_via_bar(lib, g)
            hh, ch, dh = snap(lib, g)
            check("hide_no_advance", hh == h1 and dh < d1)

            lib.tap(g, "Down")
            lib.step(g, 10)
            hd, cd, dd = snap(lib, g)
            check("hidden_down_no_advance", hd == h1 and cd == c1)
            check("hidden_down_stays_hidden", dd == dh)

            lib.tap(g, "Space")
            lib.step(g, 10)
            hr, cr, dr = snap(lib, g)
            check("hidden_space_restores_no_advance", hr == h1 and cr == c1 and dr > dh)

            lib.tap(g, "Space")
            lib.step(g, SETTLE)
            ha, _, _ = snap(lib, g)
            check("advance_after_restore", ha == h1 + 1)

            # Left-click restore control (unchanged behaviour).
            hb, _, _ = snap(lib, g)
            hide_via_bar(lib, g)
            hh2, _, dh2 = snap(lib, g)
            lib.click(g, 300.0, 300.0, 0)
            lib.step(g, 10)
            hr2, _, dr2 = snap(lib, g)
            check("hidden_click_restores_no_advance", hh2 == hb and hr2 == hb and dr2 > dh2)
        finally:
            lib.lib.nexas_game_destroy(g)
            tmp.cleanup()

        # Session B: KeyA bound to Down (settings row 161). Bound Down is
        # pad bit 8: advances while visible, restores while hidden.
        tmp, g = open_game(lib, game, settings={"Keys": {"161": "Down"}})
        try:
            h0, c0, d0 = snap(lib, g)
            lib.tap(g, "Down")
            lib.step(g, SETTLE)
            h1, c1, d1 = snap(lib, g)
            check("bound_down_visible_advances", h1 == h0 + 1)

            hide_via_bar(lib, g)
            hh, ch, dh = snap(lib, g)
            lib.tap(g, "Down")
            lib.step(g, 10)
            hr, cr, dr = snap(lib, g)
            check("bound_down_hidden_restores_no_advance", hh == h1 and hr == h1 and cr == c1 and dr > dh)

            lib.tap(g, "Down")
            lib.step(g, SETTLE)
            ha, _, _ = snap(lib, g)
            check("bound_down_advances_after_restore", ha == h1 + 1)
        finally:
            lib.lib.nexas_game_destroy(g)
            tmp.cleanup()

        out["ok"] = not failures
    except Exception as exc:  # failure codes only, no raw messages
        failures.append("internal_" + type(exc).__name__)
    finally:
        os.dup2(saved_stderr, 2)
        os.close(saved_stderr)
        os.close(devnull)
        print(json.dumps(out, sort_keys=True))
    return 0 if out["ok"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
