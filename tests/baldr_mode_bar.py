#!/usr/bin/env python3
"""BALDR SKY Steam VN Auto/Skip mode-bar regression test.

Drives the real player headlessly with fresh temporary save/settings
directories. Output is limited to aggregate counts, geometry, booleans and
sanitized failure codes; no dialogue, names or raw game output is printed.
"""
import argparse
import ctypes as ct
import json
from pathlib import Path
import tempfile

from baldr_save_tabs import DrawItem, Lib as BaseLib

BAR_Y = 571.0
BAR_H = 29.0
AUTO_X = 435.0
SKIP_X = 430.0
PIN_X = 25.0
PIN_W = 29.0
CLOSE_X = 55.0
CLOSE_W = 39.0
SLIDER_X = 114.0
SLIDER_W = 200.0
CONTROL_BAR_X = 195.0
AUTO_BTN_X = CONTROL_BAR_X + 215.0 + 19.5
SKIP_BTN_X = CONTROL_BAR_X + 255.0 + 19.5


class Lib(BaseLib):
    def draw_items(self, g):
        items = ct.POINTER(DrawItem)()
        strings = ct.c_char_p()
        ssize = ct.c_int32()
        n = self.lib.nexas_game_draw(g, ct.byref(items), ct.byref(strings), ct.byref(ssize))
        out = []
        for i in range(max(0, n)):
            it = items[i]
            out.append({
                "kind": int(it.kind), "texture": int(it.texture), "flags": int(it.flags),
                "sx": float(it.sx), "sy": float(it.sy), "sw": float(it.sw), "sh": float(it.sh),
                "x": float(it.x), "y": float(it.y), "w": float(it.w), "h": float(it.h),
                "opacity": float(it.opacity), "aux": int(it.aux), "aux2": int(it.aux2),
            })
        return out

    def state(self, g):
        return self.call(g, "State")

    def history_len(self, g):
        hist = self.call(g, "History")
        return len(hist) if isinstance(hist, list) else -1

    def window_visible(self, g):
        cap = self.call(g, "Capture", AtChoice=False)
        if not isinstance(cap, dict):
            return False
        scene = cap.get("Scene")
        vm = cap.get("Vm")
        return (isinstance(vm, dict) and bool(vm.get("Program")) and
                isinstance(scene, dict) and scene.get("WindowVisible") is True)


def move(lib, g, x, y, frames=12):
    lib.pointer(g, 0, x, y, 0)
    lib.step(g, frames)


def reach_visible_story(lib, g, out):
    for ms in range(0, 30000, 16):
        lib.step(g, 1)
        if ms % 500 < 16:
            for typ in (0, 1, 2):
                lib.pointer(g, typ, 400.0, 235.0, 0)
        if ms % 250 < 16 and lib.state(g).get("CanSave") and lib.history_len(g) > 0 \
                and lib.window_visible(g):
            out["ready_ms"] = ms
            return True
    return False


def find(items, x, y, w, h, tol=0.75):
    for it in items:
        if it["kind"] != 0:
            continue
        if all(abs(it[k] - v) <= tol for k, v in (("x", x), ("y", y), ("w", w), ("h", h))):
            return it
    return None


def has(items, x, y, w, h, tol=0.75):
    return find(items, x, y, w, h, tol) is not None


def pin_base(items, bx, bar_y=BAR_Y):
    return sprite_flags_ok(find(items, bx + PIN_X, bar_y, PIN_W, BAR_H))


def close_base(items, bx, bar_y=BAR_Y):
    return sprite_flags_ok(find(items, bx + CLOSE_X, bar_y, CLOSE_W, BAR_H))


PIN_ICON_X_OFF = 9.0
PIN_ICON_W = 11.0
PIN_ICON_H = 10.0
PIN_SRC_X = 49.0
PIN_SRC_SY = 39.0
PIN_SRC_SW = 11.0
PIN_SRC_SH = 10.0
PIN_PINNED_Y_OFF = 9.0
PIN_UNPINNED_Y_OFF = -19.0


def pin_icon_item(items, bx, y):
    for it in items:
        if it["kind"] != 0:
            continue
        if abs(it["x"] - (bx + PIN_X + PIN_ICON_X_OFF)) <= 0.75 and                 abs(it["y"] - y) <= 0.75 and abs(it["w"] - PIN_ICON_W) <= 0.75 and                 abs(it["h"] - PIN_ICON_H) <= 0.75 and abs(it["sx"] - PIN_SRC_X) <= 0.75 and                 abs(it["sy"] - PIN_SRC_SY) <= 0.75 and abs(it["sw"] - PIN_SRC_SW) <= 0.75 and                 abs(it["sh"] - PIN_SRC_SH) <= 0.75:
            return it
    return None


def pin_icon_pinned(items, bx, bar_y=BAR_Y):
    return sprite_flags_ok(pin_icon_item(items, bx, bar_y + PIN_PINNED_Y_OFF))


def pin_icon_unpinned(items, bx, bar_y=BAR_Y):
    return sprite_flags_ok(pin_icon_item(items, bx, bar_y + PIN_UNPINNED_Y_OFF))


def pin_icon_texture(items, bx, y):
    it = pin_icon_item(items, bx, y)
    return it["texture"] if it is not None else -1


def sprite_flags_ok(item):
    return item is not None and item["flags"] == 0 and item["aux"] == 0


def close_icon(items, bx):
    it = find(items, bx + CLOSE_X + 14.0, BAR_Y + 6.0, 12.0, 11.0)
    return sprite_flags_ok(it)


def pin_hover(items, bx):
    overlay = sprite_flags_ok(find(items, bx + PIN_X + 7.0, BAR_Y + 7.0, 15.0, 15.0))
    underline = sprite_flags_ok(find(items, bx + PIN_X, BAR_Y + 24.0, PIN_W, 5.0))
    return overlay and underline


def close_hover(items, bx):
    overlay = sprite_flags_ok(find(items, bx + CLOSE_X, BAR_Y + 8.0, 4.0, 7.0))
    underline = sprite_flags_ok(find(items, bx + CLOSE_X, BAR_Y + 24.0, CLOSE_W, 5.0))
    return overlay and underline


def bar_background(items, bx):
    return sprite_flags_ok(find(items, bx + 95.0, BAR_Y, 239.0, BAR_H))


def knob_item(items, bx):
    for it in items:
        if it["kind"] != 0:
            continue
        if abs(it["y"] - (BAR_Y + 3.0)) < 0.8 and abs(it["w"] - 11.0) < 0.8 and \
                abs(it["h"] - 17.0) < 0.8 and bx + SLIDER_X - 10.0 <= it["x"] <= bx + SLIDER_X + SLIDER_W + 10.0:
            return it
    return None


def open_game(lib, game, save_dir, settings_text=None):
    save_dir.mkdir(parents=True, exist_ok=True)
    settings = save_dir / "settings.json"
    if settings_text is not None:
        settings.write_text(settings_text)
    g = ct.c_void_p(lib.lib.nexas_game_create())
    rc = lib.lib.nexas_game_open(
        g, str(game).encode("utf-8"), str(save_dir).encode("utf-8"), str(settings).encode("utf-8"))
    return g, rc


def close_game(lib, g):
    lib.lib.nexas_game_destroy(g)


def enable_mode(lib, g, skip):
    x = SKIP_BTN_X if skip else AUTO_BTN_X
    move(lib, g, 300.0, 300.0)
    move(lib, g, x, 585.0)
    if not lib.state(g).get("ControlBar"):
        return False
    lib.click(g, x, 585.0, 0)
    lib.step(g, 2)
    return bool(lib.state(g).get("Skip" if skip else "Auto"))


def run_auto_phase(lib, game, tmp, out, failures):
    def fail(code):
        if code not in failures:
            failures.append(code)

    save_dir = Path(tmp) / "auto"
    g, rc = open_game(lib, game, save_dir)
    if rc != 0:
        fail("auto_open")
        return
    try:
        if not reach_visible_story(lib, g, out):
            fail("auto_ready")
            return
        out["ready_ms"] = -1

        if not enable_mode(lib, g, False):
            fail("auto_not_enabled")
            return
        move(lib, g, 600.0, 585.0, 16)
        items = lib.draw_items(g)
        out["auto_idle"] = {
            "background": bar_background(items, AUTO_X),
            "pin_base": pin_base(items, AUTO_X),
            "close_base": close_base(items, AUTO_X),
            "pin_icon_unpinned": pin_icon_unpinned(items, AUTO_X),
            "pin_icon_pinned": pin_icon_pinned(items, AUTO_X),
            "close_icon": close_icon(items, AUTO_X),
            "pin_hover": pin_hover(items, AUTO_X),
            "close_hover": close_hover(items, AUTO_X),
        }
        unpinned_tex = pin_icon_texture(items, AUTO_X, BAR_Y + PIN_UNPINNED_Y_OFF)
        unpinned_item = pin_icon_item(items, AUTO_X, BAR_Y + PIN_UNPINNED_Y_OFF)
        out["auto_pin_icon_unpinned"] = {
            k: round(unpinned_item[k], 2) if isinstance(unpinned_item[k], float) else unpinned_item[k]
            for k in ("sx", "sy", "sw", "sh", "x", "y", "w", "h", "flags", "aux", "texture")
        } if unpinned_item is not None else None
        if not out["auto_idle"]["background"]:
            fail("auto_background_missing")
        if not out["auto_idle"]["pin_base"] or not out["auto_idle"]["close_base"]:
            fail("auto_mode_buttons_missing")
        if not out["auto_idle"]["pin_icon_unpinned"] or not out["auto_idle"]["close_icon"]:
            fail("auto_mode_icons_missing")
        if out["auto_idle"]["pin_icon_pinned"]:
            fail("auto_mode_initially_pinned_icon")
        if out["auto_idle"]["pin_hover"] or out["auto_idle"]["close_hover"]:
            fail("auto_mode_hover_outside_buttons")

        # Pin hover geometry.
        move(lib, g, AUTO_X + PIN_X + 14.5, BAR_Y + 14.5, 12)
        items = lib.draw_items(g)
        ah = pin_hover(items, AUTO_X)
        ach = close_hover(items, AUTO_X)
        out["auto_hover_pin"] = {"pin": ah, "close": ach}
        if not ah or ach:
            fail("auto_pin_hover_geometry")

        # Close hover geometry.
        move(lib, g, AUTO_X + CLOSE_X + 19.5, BAR_Y + 14.5, 12)
        items = lib.draw_items(g)
        ch = close_hover(items, AUTO_X)
        ph = pin_hover(items, AUTO_X)
        out["auto_hover_close"] = {"close": ch, "pin": ph}
        if not ch or ph:
            fail("auto_close_hover_geometry")

        # Slider: no button hover, clicking the track at 25% moves the knob to auto_speed 8/32.
        move(lib, g, AUTO_X + SLIDER_X + 50.0, BAR_Y + 14.5, 12)
        items = lib.draw_items(g)
        out["auto_hover_slider"] = {"pin": pin_hover(items, AUTO_X), "close": close_hover(items, AUTO_X),
                                    "knob": knob_item(items, AUTO_X) is not None}
        if out["auto_hover_slider"]["pin"] or out["auto_hover_slider"]["close"]:
            fail("auto_slider_hover_leak")
        if not out["auto_hover_slider"]["knob"]:
            fail("auto_slider_knob_missing")
        lib.click(g, AUTO_X + SLIDER_X + 50.0, BAR_Y + 14.5, 0)
        lib.step(g, 2)
        if not lib.state(g).get("Auto"):
            fail("auto_slider_closed_mode")
        items = lib.draw_items(g)
        knob = knob_item(items, AUTO_X)
        expected_knob_center = AUTO_X + SLIDER_X + 50.0
        out["auto_slider_knob_center"] = round(knob["x"] + 5.5, 2) if knob else None
        if knob is None or abs(knob["x"] + 5.5 - expected_knob_center) > 0.75:
            fail("auto_slider_knob_position")

        # Close button clears Auto and the bar slides away.
        hist_before = lib.history_len(g)
        move(lib, g, AUTO_X + CLOSE_X + 19.5, BAR_Y + 14.5, 1)
        lib.click(g, AUTO_X + CLOSE_X + 19.5, BAR_Y + 14.5, 0)
        lib.step(g, 2)
        out["auto_close"] = {
            "auto_after": bool(lib.state(g).get("Auto")),
            "skip_after": bool(lib.state(g).get("Skip")),
            "history_delta": lib.history_len(g) - hist_before,
        }
        if out["auto_close"]["auto_after"] or out["auto_close"]["skip_after"]:
            fail("auto_close_did_not_clear")
        lib.step(g, 16)
        items = lib.draw_items(g)
        out["auto_closed_bar_gone"] = not bar_background(items, AUTO_X) and not pin_base(items, AUTO_X) \
            and not close_base(items, AUTO_X)
        if not out["auto_closed_bar_gone"]:
            fail("auto_bar_still_drawn_after_close")

        # Pin: click toggles, pinned bar holds after the pointer leaves; click again releases.
        if not enable_mode(lib, g, False):
            fail("auto_reenable_pin")
            return
        move(lib, g, 600.0, 585.0, 16)
        items = lib.draw_items(g)
        if pin_icon_pinned(items, AUTO_X) or not pin_icon_unpinned(items, AUTO_X):
            fail("auto_pin_initial_icon")
        move(lib, g, AUTO_X + PIN_X + 14.5, BAR_Y + 14.5, 12)
        lib.click(g, AUTO_X + PIN_X + 14.5, BAR_Y + 14.5, 0)
        lib.step(g, 2)
        items = lib.draw_items(g)
        pinned_on = pin_icon_pinned(items, AUTO_X) and not pin_icon_unpinned(items, AUTO_X)
        pinned_tex = pin_icon_texture(items, AUTO_X, BAR_Y + PIN_PINNED_Y_OFF)
        pinned_item = pin_icon_item(items, AUTO_X, BAR_Y + PIN_PINNED_Y_OFF)
        out["auto_pin_icon_pinned"] = {
            k: round(pinned_item[k], 2) if isinstance(pinned_item[k], float) else pinned_item[k]
            for k in ("sx", "sy", "sw", "sh", "x", "y", "w", "h", "flags", "aux", "texture")
        } if pinned_item is not None else None
        flag_tex_ok = unpinned_tex >= 0 and pinned_tex >= 0 and pinned_tex == unpinned_tex
        move(lib, g, 300.0, 300.0, 16)
        items = lib.draw_items(g)
        holds_pinned = bar_background(items, AUTO_X) and pin_base(items, AUTO_X) and close_base(items, AUTO_X)
        hover_cleared = not pin_hover(items, AUTO_X) and not close_hover(items, AUTO_X)
        out["auto_pin_on"] = {"icon": pinned_on, "holds": holds_pinned, "hover_cleared": hover_cleared,
                              "raw_texture": flag_tex_ok}
        out["auto_pin_textures"] = {"pinned": pinned_tex, "unpinned": unpinned_tex}
        if not pinned_on or not holds_pinned:
            fail("auto_pin_on")
        if not hover_cleared:
            fail("auto_pin_hover_stuck")
        if not flag_tex_ok:
            fail("auto_pin_texture_mismatch")
        move(lib, g, AUTO_X + PIN_X + 14.5, BAR_Y + 14.5, 12)
        lib.click(g, AUTO_X + PIN_X + 14.5, BAR_Y + 14.5, 0)
        lib.step(g, 2)
        items = lib.draw_items(g)
        pinned_off = pin_icon_unpinned(items, AUTO_X) and not pin_icon_pinned(items, AUTO_X)
        off_tex = pin_icon_texture(items, AUTO_X, BAR_Y + PIN_UNPINNED_Y_OFF)
        off_tex_ok = off_tex == unpinned_tex
        move(lib, g, 300.0, 300.0, 16)
        items = lib.draw_items(g)
        hides = not bar_background(items, AUTO_X) and not pin_base(items, AUTO_X)
        out["auto_pin_off"] = {"icon": pinned_off, "hides": hides, "raw_texture": off_tex_ok}
        if not pinned_off or not hides:
            fail("auto_pin_off")
        if not off_tex_ok:
            fail("auto_pin_texture_restore")

        # Leave Auto pinned, close it, reopen it: pin state persists across Auto sessions.
        move(lib, g, AUTO_X + PIN_X + 14.5, BAR_Y + 14.5, 12)
        lib.click(g, AUTO_X + PIN_X + 14.5, BAR_Y + 14.5, 0)
        lib.step(g, 2)
        lib.click(g, AUTO_X + CLOSE_X + 19.5, BAR_Y + 14.5, 0)
        lib.step(g, 16)
        closed = not bool(lib.state(g).get("Auto"))
        if not enable_mode(lib, g, False):
            fail("auto_reopen_pinned")
            return
        move(lib, g, 600.0, 585.0, 16)
        items = lib.draw_items(g)
        persists = pin_icon_pinned(items, AUTO_X) and not pin_icon_unpinned(items, AUTO_X)
        move(lib, g, 300.0, 300.0, 16)
        items = lib.draw_items(g)
        stays = bar_background(items, AUTO_X) and pin_base(items, AUTO_X)
        out["auto_pin_persist"] = {"closed": closed, "icon": persists, "holds": stays}
        if not closed or not persists or not stays:
            fail("auto_pin_persist")
    finally:
        close_game(lib, g)


def skip_session(lib, game, tmp, name, out, failures, body):
    def fail(code):
        if code not in failures:
            failures.append(code)

    save_dir = Path(tmp) / name
    g, rc = open_game(lib, game, save_dir, '{"SkipSpeed": 0, "Options": {"121": 0}}')
    if rc != 0:
        fail(name + "_open")
        return
    try:
        if not reach_visible_story(lib, g, {}):
            fail(name + "_ready")
            return
        body(g, fail)
    finally:
        close_game(lib, g)


def run_skip_phases(lib, game, tmp, out, failures):
    # Geometry + hover + auto/skip pin isolation in one fresh session.
    def geom_body(g, fail):
        # Pin Auto first and close it: Skip must still start unpinned.
        if not enable_mode(lib, g, False):
            fail("skip_isolation_auto")
            return
        move(lib, g, 600.0, 585.0, 16)
        move(lib, g, AUTO_X + PIN_X + 14.5, BAR_Y + 14.5, 12)
        lib.click(g, AUTO_X + PIN_X + 14.5, BAR_Y + 14.5, 0)
        lib.step(g, 2)
        lib.click(g, AUTO_X + CLOSE_X + 19.5, BAR_Y + 14.5, 0)
        lib.step(g, 16)
        if lib.state(g).get("Auto"):
            fail("skip_isolation_auto_close")
            return
        if not enable_mode(lib, g, True):
            fail("skip_not_enabled")
            return
        move(lib, g, 600.0, 585.0, 12)
        if not lib.state(g).get("Skip"):
            fail("skip_ended_before_geometry")
            return
        items = lib.draw_items(g)
        out["skip_idle"] = {
            "background": bar_background(items, SKIP_X),
            "pin_base": pin_base(items, SKIP_X),
            "close_base": close_base(items, SKIP_X),
            "pin_icon_unpinned": pin_icon_unpinned(items, SKIP_X),
            "pin_icon_pinned": pin_icon_pinned(items, SKIP_X),
            "close_icon": close_icon(items, SKIP_X),
            "knob": knob_item(items, SKIP_X) is not None,
        }
        if not all(out["skip_idle"][k] for k in
                   ("background", "pin_base", "close_base", "pin_icon_unpinned", "close_icon", "knob")):
            fail("skip_mode_bar_geometry")
        if out["skip_idle"]["pin_icon_pinned"]:
            fail("skip_pin_not_isolated_from_auto_pin")
        move(lib, g, SKIP_X + PIN_X + 14.5, BAR_Y + 14.5, 10)
        items = lib.draw_items(g)
        sh = pin_hover(items, SKIP_X)
        move(lib, g, SKIP_X + CLOSE_X + 19.5, BAR_Y + 14.5, 10)
        items = lib.draw_items(g)
        sch = close_hover(items, SKIP_X)
        out["skip_hover"] = {"pin": sh, "close": sch}
        if not sh:
            fail("skip_pin_hover_geometry")
        if not sch:
            fail("skip_close_hover_geometry")

    skip_session(lib, game, tmp, "skip_geom", out, failures, geom_body)

    # Close button clears Skip and the bar slides away.
    def close_body(g, fail):
        if not enable_mode(lib, g, True):
            fail("skip_close_enable")
            return
        move(lib, g, SKIP_X + CLOSE_X + 19.5, BAR_Y + 14.5, 12)
        if not lib.state(g).get("Skip"):
            fail("skip_ended_before_close")
            return
        lib.click(g, SKIP_X + CLOSE_X + 19.5, BAR_Y + 14.5, 0)
        lib.step(g, 2)
        out["skip_close"] = {
            "auto_after": bool(lib.state(g).get("Auto")),
            "skip_after": bool(lib.state(g).get("Skip")),
        }
        if out["skip_close"]["auto_after"] or out["skip_close"]["skip_after"]:
            fail("skip_close_did_not_clear")
        lib.step(g, 16)
        items = lib.draw_items(g)
        out["skip_closed_bar_gone"] = not bar_background(items, SKIP_X) and not pin_base(items, SKIP_X)
        if not out["skip_closed_bar_gone"]:
            fail("skip_bar_still_drawn_after_close")

    skip_session(lib, game, tmp, "skip_close", out, failures, close_body)

    # Pin on: pinned Skip bar stays after the pointer leaves.
    def pin_on_body(g, fail):
        if not enable_mode(lib, g, True):
            fail("skip_pin_on_enable")
            return
        move(lib, g, 600.0, 585.0, 12)
        move(lib, g, SKIP_X + PIN_X + 14.5, BAR_Y + 14.5, 8)
        lib.click(g, SKIP_X + PIN_X + 14.5, BAR_Y + 14.5, 0)
        lib.step(g, 2)
        items = lib.draw_items(g)
        icon = pin_icon_pinned(items, SKIP_X) and not pin_icon_unpinned(items, SKIP_X)
        move(lib, g, 300.0, 300.0, 16)
        items = lib.draw_items(g)
        holds = bar_background(items, SKIP_X) and pin_base(items, SKIP_X)
        out["skip_pin_on"] = {"icon": icon, "holds": holds}
        if not icon or not holds:
            fail("skip_pin_on")

    skip_session(lib, game, tmp, "skip_pin_on", out, failures, pin_on_body)

    # Pin off: second click returns to the unpinned icon and the bar leaves with the pointer.
    def pin_off_body(g, fail):
        if not enable_mode(lib, g, True):
            fail("skip_pin_off_enable")
            return
        move(lib, g, 600.0, 585.0, 12)
        move(lib, g, SKIP_X + PIN_X + 14.5, BAR_Y + 14.5, 8)
        lib.click(g, SKIP_X + PIN_X + 14.5, BAR_Y + 14.5, 0)
        lib.step(g, 2)
        lib.click(g, SKIP_X + PIN_X + 14.5, BAR_Y + 14.5, 0)
        lib.step(g, 2)
        items = lib.draw_items(g)
        icon = pin_icon_unpinned(items, SKIP_X) and not pin_icon_pinned(items, SKIP_X)
        move(lib, g, 300.0, 300.0, 16)
        items = lib.draw_items(g)
        hides = not bar_background(items, SKIP_X) and not pin_base(items, SKIP_X)
        out["skip_pin_off"] = {"icon": icon, "hides": hides}
        if not icon or not hides:
            fail("skip_pin_off")

    skip_session(lib, game, tmp, "skip_pin_off", out, failures, pin_off_body)


def run_slide_phase(lib, game, tmp, out, failures):
    def fail(code):
        if code not in failures:
            failures.append(code)

    save_dir = Path(tmp) / "slide"
    g, rc = open_game(lib, game, save_dir)
    if rc != 0:
        fail("slide_open")
        return
    try:
        if not reach_visible_story(lib, g, {}):
            fail("slide_ready")
            return
        move(lib, g, 300.0, 300.0, 4)
        lib.call(g, "ToggleAuto")
        lib.step(g, 1)
        if not lib.state(g).get("Auto"):
            fail("slide_auto")
            return
        # Pointer enters the strip without a time step; the bar then rises one frame per step.
        lib.pointer(g, 0, 600.0, 585.0, 0)
        offsets_ok = True
        partial_base_y = None
        partial_click_ok = False
        steps = 0
        for n in range(1, 12):
            lib.step(g, 1)
            items = lib.draw_items(g)
            base = None
            for it in items:
                if it["kind"] == 0 and abs(it["x"] - (AUTO_X + PIN_X)) <= 0.75 and \
                        abs(it["w"] - PIN_W) <= 0.75 and abs(it["h"] - BAR_H) <= 0.75 and \
                        560.0 <= it["y"] <= 601.0:
                    base = it
                    break
            if base is None:
                continue
            by = base["y"]
            icon = pin_icon_item(items, AUTO_X, by + PIN_UNPINNED_Y_OFF)
            close_it = find(items, AUTO_X + CLOSE_X + 14.0, by + 6.0, 12.0, 11.0)
            if not sprite_flags_ok(icon) or not sprite_flags_ok(close_it):
                offsets_ok = False
            if 575.0 <= by <= 584.0:
                partial_base_y = round(by, 2)
                steps = n
                cx = AUTO_X + PIN_X + 14.5
                cy = by + 14.5
                lib.pointer(g, 0, cx, cy, 0)
                lib.pointer(g, 1, cx, cy, 0)
                lib.pointer(g, 2, cx, cy, 0)
                after = lib.draw_items(g)
                partial_click_ok = (pin_icon_pinned(after, AUTO_X, by) and
                                    pin_icon_item(after, AUTO_X, by + PIN_UNPINNED_Y_OFF) is None)
                break
        out["slide"] = {"base_y": partial_base_y, "steps": steps, "offsets": offsets_ok,
                        "click": partial_click_ok}
        if partial_base_y is None:
            fail("slide_partial_missing")
        if not offsets_ok:
            fail("slide_geometry_mismatch")
        if not partial_click_ok:
            fail("slide_click_mismatch")
    finally:
        close_game(lib, g)


def main():
    parser = argparse.ArgumentParser(description="BALDR SKY Steam VN Auto/Skip mode-bar regression")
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
    out = {"ok": False, "failures": failures, "ready_ms": -1}
    with tempfile.TemporaryDirectory(prefix="baldr_mode_bar_") as tmp:
        run_auto_phase(lib, game, tmp, out, failures)
        run_skip_phases(lib, game, tmp, out, failures)
        run_slide_phase(lib, game, tmp, out, failures)
        out["ok"] = not failures
    print(json.dumps(out, sort_keys=True))
    return 0 if out["ok"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
