#!/usr/bin/env python3
"""BALDR SKY Steam VN control bar regression test (spoiler-free counts only).

Drives the real player headlessly with a fresh temporary save/settings
directory.  Output is limited to aggregate counts, geometry, texture ids and
failure codes.
"""
import argparse
import ctypes as ct
import hashlib
import json
from pathlib import Path
import tempfile

from baldr_save_tabs import DrawItem, Lib as BaseLib

GAME_W = 800.0
GAME_H = 600.0
BAR_X = 195.0
BAR_TOP = 571.0
BAR_HEIGHT = 29.0
BAR_BOTTOM = BAR_TOP + BAR_HEIGHT

# ControlBar.spm frames 0/1/2 (base), 5/6 (pin icon), 7..16 (icons).
BASE_SRC = {29: (70.0, 35.0, 29.0, 29.0), 39: (100.0, 35.0, 39.0, 29.0), 79: (140.0, 35.0, 79.0, 29.0)}
# name, Button.dat X, width, icon source rect (sx, sy, sw, sh), icon dest offset (dx, dy)
BUTTONS = [
    ("pin", 25.0, 29.0, (5.0, 5.0, 11.0, 10.0), (9.0, 9.0)),
    ("hide", 55.0, 39.0, (24.0, 5.0, 12.0, 11.0), (14.0, 6.0)),
    ("voice", 95.0, 39.0, (45.0, 3.0, 11.0, 13.0), (16.0, 5.0)),
    ("prev", 135.0, 39.0, (66.0, 4.0, 8.0, 13.0), (17.0, 5.0)),
    ("backlog", 175.0, 39.0, (84.0, 5.0, 11.0, 12.0), (14.0, 6.0)),
    ("auto", 215.0, 39.0, (105.0, 4.0, 11.0, 13.0), (16.0, 5.0)),
    ("skip", 255.0, 39.0, (125.0, 4.0, 12.0, 13.0), (15.0, 6.0)),
    ("next", 295.0, 39.0, (146.0, 4.0, 8.0, 13.0), (16.0, 6.0)),
    ("save", 335.0, 79.0, (160.0, 7.0, 42.0, 8.0), (20.0, 8.0)),
    ("load", 415.0, 79.0, (208.0, 7.0, 42.0, 8.0), (21.0, 8.0)),
    ("config", 495.0, 79.0, (3.0, 25.0, 62.0, 8.0), (11.0, 8.0)),
]
OVERLAY_PIN = ((3.0, 43.0, 15.0, 15.0), (7.0, 7.0))
OVERLAY_OTHER = ((29.0, 47.0, 4.0, 7.0), (0.0, 8.0))
UNDERLINE_SRC = (70.0, 27.0, 79.0, 5.0)
UNDERLINE_DY = 24.0
PIN_FLIP_IMAGE_H = 64.0  # ControlBar.png height; frame 6 (unpinned) is FlipY


class Lib(BaseLib):
    def __init__(self, build):
        super().__init__(build)
        self.lib.nexas_game_key.argtypes = [ct.c_void_p, ct.c_char_p, ct.c_int32]
        self.lib.nexas_game_key.restype = None

    def key(self, g, name, down):
        self.lib.nexas_game_key(g, name.encode("utf-8"), 1 if down else 0)

    def tap(self, g, name):
        self.key(g, name, True)
        self.step(g, 2)
        self.key(g, name, False)
        self.step(g, 2)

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

    def capture_state(self, g):
        """Stable fingerprint of a valid story capture, or None for an empty/error capture."""
        cap = self.call(g, "Capture", AtChoice=False)
        if not isinstance(cap, dict):
            return None
        vm = cap.get("Vm")
        scene = cap.get("Scene")
        summary = cap.get("Summary")
        if not isinstance(vm, dict) or not vm.get("Program") or not isinstance(scene, dict):
            return None
        if scene.get("WindowVisible") is not True:
            return None
        if not isinstance(summary, str) or not summary:
            return None
        hist = self.call(g, "History")
        if not isinstance(hist, list) or not hist:
            return None
        stable = {
            "program": vm.get("Program"),
            "pc": vm.get("Pc"),
            "summary": summary,
            "background": scene.get("BackgroundRow"),
            "message_source": scene.get("MessageSource"),
            "message_end": scene.get("MessageEnd"),
            "window_visible": scene.get("WindowVisible"),
            "choices": [(c.get("Value"), c.get("Text")) for c in scene.get("Choices", []) if isinstance(c, dict)],
        }
        blob = json.dumps(stable, sort_keys=True, ensure_ascii=True).encode("utf-8")
        return hashlib.sha1(blob).hexdigest()


def button_center(index):
    _, x, width, _, _ = BUTTONS[index]
    return BAR_X + x + width / 2.0, 585.0


def button_rect(index):
    _, x, width, _, _ = BUTTONS[index]
    bx = BAR_X + x
    return bx, BAR_TOP, bx + width, BAR_BOTTOM


def expected_bar_geometry(hover=None, pinned=False):
    out = []
    for index, (_, x, width, icon_src, (icon_dx, icon_dy)) in enumerate(BUTTONS):
        bx = BAR_X + x
        base_src = BASE_SRC[width]
        out.append(base_src + (bx, BAR_TOP, float(width), 29.0, 1.0))
        if index == 0:
            sy = icon_src[1] if pinned else PIN_FLIP_IMAGE_H - (icon_src[1] + icon_src[3])
            src = (icon_src[0], sy, icon_src[2], icon_src[3])
        else:
            src = icon_src
        out.append(src + (bx + icon_dx, BAR_TOP + icon_dy, icon_src[2], icon_src[3], 1.0))
        if hover == index:
            overlay_src, (overlay_dx, overlay_dy) = OVERLAY_PIN if index == 0 else OVERLAY_OTHER
            out.append(overlay_src + (bx + overlay_dx, BAR_TOP + overlay_dy,
                                      overlay_src[2], overlay_src[3], 1.0))
            # Frame 17 is authored 79x5 covering the widest button; the exe sets the
            # child sprite width from the button's base frame, so narrow buttons scale
            # horizontally from source width 79 to the 29/39/79px base width.
            out.append(UNDERLINE_SRC + (bx, BAR_TOP + UNDERLINE_DY, float(width), 5.0, 1.0))
    return sorted(tuple(round(v, 2) for v in item) for item in out)


def geom_of(item):
    return tuple(round(item[k], 2) for k in ("sx", "sy", "sw", "sh", "x", "y", "w", "h", "opacity"))


def validate_bar(items, hover, pinned, base_tex, failures, geometry, tag):
    expected = expected_bar_geometry(hover, pinned)
    # Find the pin icon by its destination rect (same for frame 5 and frame 6).
    pin_bx = BAR_X + BUTTONS[0][1]
    pin_dx, pin_dy = BUTTONS[0][4]
    pin_x, pin_y = pin_bx + pin_dx, BAR_TOP + pin_dy
    pin_item = None
    for it in items:
        if it["kind"] == 0 and round(it["x"], 2) == round(pin_x, 2) and round(it["y"], 2) == round(pin_y, 2):
            pin_item = it
            break
    if pin_item is None:
        failures.append(f"pin_icon_missing_{tag}")
        return 0
    pin_tex = pin_item["texture"]
    if pinned:
        if pin_item["sy"] != 5.0:
            failures.append(f"pin_pinned_sy_{tag}")
        if pin_tex != base_tex:
            failures.append(f"pin_pinned_texture_{tag}")
    else:
        if pin_item["sy"] != PIN_FLIP_IMAGE_H - 15.0:
            failures.append(f"pin_unpinned_sy_{tag}")
        if pin_tex == base_tex:
            failures.append(f"pin_unpinned_texture_{tag}")

    allowed_textures = {base_tex, pin_tex}
    actual = sorted(geom_of(it) for it in items
                    if it["kind"] == 0 and it["texture"] in allowed_textures)
    if actual != expected:
        failures.append(f"geometry_{tag}")
        return len(actual)
    for it in items:
        if it["kind"] != 0 or it["texture"] not in allowed_textures:
            continue
        if it["x"] < BAR_X + 25.0 - 0.5 or it["x"] + it["w"] > 800.0 - 31.0 + 0.5:
            failures.append(f"overhang_x_{tag}")
        if it["y"] < BAR_TOP - 0.5 or it["y"] + it["h"] > BAR_BOTTOM + 0.5:
            failures.append(f"overhang_y_{tag}")
    # Explicitly record the narrow (39px) and wide (79px) hover frame offsets.
    for idx, key in ((1, "short"), (8, "wide")):
        if hover != idx:
            continue
        bx, _, _, _ = button_rect(idx)
        width = BUTTONS[idx][2]
        for it in items:
            if it["kind"] != 0:
                continue
            if (it["sx"], it["sy"], it["sw"], it["sh"]) == UNDERLINE_SRC:
                geometry[f"underline_{key}"] = [it["x"], it["y"], it["w"], it["h"]]
                if it["x"] != bx or it["y"] != BAR_TOP + UNDERLINE_DY or it["w"] != width or it["h"] != 5.0:
                    failures.append(f"underline_offset_{key}")
            if idx != 0 and (it["sx"], it["sy"], it["sw"], it["sh"]) == OVERLAY_OTHER[0]:
                geometry[f"overlay4_{key}"] = [it["x"], it["y"], it["w"], it["h"]]
                if it["x"] < bx or it["x"] + it["w"] > bx + width:
                    failures.append(f"overlay4_overhang_{key}")
    return len(actual)


def has_backdrop(items):
    return any(it["kind"] == 1 and abs(it["x"]) < 0.5 and abs(it["y"]) < 0.5 and
               abs(it["w"] - GAME_W) < 0.5 and abs(it["h"] - GAME_H) < 0.5 for it in items)


def is_save_list_screen(items):
    """Strict aggregate signature of the BALDR save/load list screen."""
    if not has_backdrop(items):
        return False
    rows = {
        (round(it["x"], 1), round(it["y"], 1))
        for it in items
        if it["kind"] == 0 and abs(it["w"] - 770.0) < 0.5 and abs(it["h"] - 50.0) < 0.5
    }
    if rows != {(0.0, 35.0 + 50.0 * i) for i in range(10)}:
        return False
    scroll = any(it["kind"] == 0 and abs(it["x"] - 770.0) < 0.5 and abs(it["y"] - 35.0) < 0.5 and
                 abs(it["w"] - 30.0) < 0.5 and abs(it["h"] - 530.0) < 0.5 for it in items)
    return scroll


def is_config_screen(items):
    if not has_backdrop(items):
        return False
    page = any(it["kind"] == 0 and abs(it["x"]) < 0.5 and abs(it["w"] - 770.0) < 0.5 and
               it["h"] >= 580.0 for it in items)
    rows = any(it["kind"] == 0 and abs(it["w"] - 770.0) < 0.5 and abs(it["h"] - 50.0) < 0.5 for it in items)
    return page and not rows


def main():
    parser = argparse.ArgumentParser(description="BALDR SKY Steam VN control bar regression")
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
    geometry = {}
    out = {
        "ok": False,
        "failures": failures,
        "ready_ms": -1,
        "idle_bar_sprites": 0,
        "hover_counts": {},
        "save_click_items": 0,
        "save_history_delta": None,
        "save_capture_changed": None,
        "save_screen_match": False,
        "return_bar_sprites": 0,
        "pin_persists": False,
        "pin_geometry": {},
        "geometry": geometry,
        "controls": {},
    }

    def fail(code):
        if code not in failures:
            failures.append(code)

    with tempfile.TemporaryDirectory(prefix="baldr_control_bar_") as tmp:
        save_dir = Path(tmp) / "game"
        save_dir.mkdir(parents=True, exist_ok=True)
        g = ct.c_void_p(lib.lib.nexas_game_create())
        try:
            rc = lib.lib.nexas_game_open(
                g, str(game).encode("utf-8"), str(save_dir).encode("utf-8"),
                str(save_dir / "settings.json").encode("utf-8")
            )
            if rc != 0:
                fail("open")
                return finish(out)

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
                        out["ready_ms"] = ms
                        break
            if not ready:
                fail("ready")
                return finish(out)

            def move(x, y):
                lib.pointer(g, 0, x, y, 0)
                lib.step(g, 12)

            def draw():
                return lib.draw_items(g)

            def base_control_texture(items):
                base0 = BASE_SRC[BUTTONS[0][2]] + (BAR_X + BUTTONS[0][1], BAR_TOP, 29.0, 29.0)
                for it in items:
                    if it["kind"] == 0 and geom_of(it)[:8] == tuple(round(v, 2) for v in base0):
                        return it["texture"]
                return -1

            # Idle control bar: exact 22 base+icon sprites, no hover extras.
            move(300.0, 300.0)
            if lib.state(g).get("ControlBar"):
                fail("control_bar_initial_open")
            move(205.0, 585.0)
            if not lib.state(g).get("ControlBar"):
                fail("control_bar_not_shown")
            idle_items = draw()
            base_tex = base_control_texture(idle_items)
            if base_tex < 0:
                fail("control_bar_not_drawn")
            idle_count = validate_bar(idle_items, None, False, base_tex, failures, geometry, "idle")
            out["idle_bar_sprites"] = idle_count
            if idle_count != 22:
                fail("idle_count")

            # 29px vertical boundary: 571..599 is inside, 570 and 600 are outside.
            save_cx, _ = button_center(8)
            for py, should_show in ((BAR_TOP, True), (BAR_TOP - 1.0, False),
                                    (BAR_BOTTOM - 1.0, True), (BAR_BOTTOM, False)):
                move(save_cx, py)
                st = lib.state(g)
                if bool(st.get("ControlBar")) != should_show:
                    fail("bar_boundary_y_" + str(int(py)))
                if should_show:
                    validate_bar(draw(), 8, False, base_tex, failures, geometry, "y" + str(int(py)))
                else:
                    if any(it["kind"] == 0 and it["texture"] == base_tex for it in draw()):
                        fail("bar_drawn_outside_" + str(int(py)))

            # Horizontal edges: 219.5 is left of Pin, 220.0 is Pin; 768.5 is Config, 769 is outside.
            for px, should_hover, idx, tag in (
                (BAR_X + 24.5, False, -1, "x_left_out"),
                (BAR_X + 25.0, True, 0, "x_left_in"),
                (BAR_X + 495.0 + 78.5, True, 10, "x_right_in"),
                (BAR_X + 495.0 + 79.0, False, -1, "x_right_out"),
            ):
                move(px, 585.0)
                if not lib.state(g).get("ControlBar"):
                    fail("bar_hidden_" + tag)
                validate_bar(draw(), None if not should_hover else idx, False, base_tex,
                             failures, geometry, tag)

            # Hover every button: exact 24 sprites (base+icon+overlay+frame17 underline).
            for idx, (name, _, _, _, _) in enumerate(BUTTONS):
                cx, cy = button_center(idx)
                move(cx, cy)
                if not lib.state(g).get("ControlBar"):
                    fail("bar_hidden_hover_" + name)
                items = draw()
                count = validate_bar(items, idx, False, base_tex, failures, geometry, "hover_" + name)
                out["hover_counts"][name] = count
                if count != 24:
                    fail("hover_count_" + name)

            # Save: strict save-list screen signature and unchanged stable story state.
            save_x, save_y = button_center(8)
            move(save_x, save_y)
            hist0 = lib.history_len(g)
            cap0 = lib.capture_state(g)
            if cap0 is None:
                fail("capture_invalid_before_save")
            lib.pointer(g, 1, save_x, save_y, 0)
            lib.step(g, 1)
            lib.pointer(g, 2, save_x, save_y, 0)
            lib.step(g, 40)
            save_items = draw()
            out["save_click_items"] = len(save_items)
            out["save_screen_match"] = is_save_list_screen(save_items)
            hd = lib.history_len(g) - hist0
            out["save_history_delta"] = hd
            cap1 = lib.capture_state(g)
            out["save_capture_changed"] = int(cap1 != cap0)
            if not out["save_screen_match"]:
                fail("save_screen_signature")
            if hd != 0:
                fail("save_advanced_history")
            if cap1 is None or cap0 is None or cap1 != cap0:
                fail("save_changed_message")

            lib.click(g, 300.0, 300.0, 1)
            lib.step(g, 45)
            if lib.history_len(g) != hist0:
                fail("save_close_advanced_history")
            cap2 = lib.capture_state(g)
            if cap2 is None or cap2 != cap0:
                fail("save_close_changed_message")

            # Return to the bar: exact idle count restored.
            move(205.0, 585.0)
            ret = validate_bar(draw(), None, False, base_tex, failures, geometry, "return")
            out["return_bar_sprites"] = ret
            if ret != 22:
                fail("control_bar_return_count")

            # Pin: unpinned frame 6 (FlipY, source sy=49, flipped texture) -> pinned
            # frame 5 (unflipped, sy=5, base texture) -> unpinned again.
            move(205.0, 585.0)
            pinned_items_before = draw()
            validate_bar(pinned_items_before, None, False, base_tex, failures, geometry, "pin_unpinned_initial")
            pin_x, pin_y = button_center(0)
            move(pin_x, pin_y)
            lib.click(g, pin_x, pin_y, 0)
            move(300.0, 300.0)
            if lib.state(g).get("ControlBar"):
                out["pin_persists"] = True
            else:
                fail("pin_did_not_hold")
            pinned_items = draw()
            pcount = validate_bar(pinned_items, None, True, base_tex, failures, geometry, "pin_pinned")
            if pcount != 22:
                fail("pinned_count")
            # Record texture ids to prove the icon actually changed and restores.
            def pin_item_of(items):
                return next((it for it in items
                             if it["kind"] == 0 and abs(it["x"] - (BAR_X + 25.0 + 9.0)) < 0.5 and
                             abs(it["y"] - (BAR_TOP + 9.0)) < 0.5), None)

            pin_before = pin_item_of(pinned_items_before)
            pin_after = pin_item_of(pinned_items)
            pin_tex_unpinned = pin_before["texture"] if pin_before else -1
            pin_tex_pinned = pin_after["texture"] if pin_after else -1
            out["pin_geometry"] = {
                "base_tex": base_tex,
                "unpinned_tex": pin_tex_unpinned,
                "unpinned_sy": pin_before["sy"] if pin_before else -1,
                "pinned_tex": pin_tex_pinned,
                "pinned_sy": pin_after["sy"] if pin_after else -1,
            }
            if pin_tex_pinned != base_tex or pin_tex_unpinned == base_tex:
                fail("pin_texture_change")
            if not pin_before or not pin_after or pin_before["sy"] != PIN_FLIP_IMAGE_H - 15.0 or pin_after["sy"] != 5.0:
                fail("pin_flip_source")

            move(pin_x, pin_y)
            lib.click(g, pin_x, pin_y, 0)
            move(300.0, 300.0)
            if lib.state(g).get("ControlBar"):
                fail("pin_did_not_release")
            move(205.0, 585.0)
            restored_items = draw()
            validate_bar(restored_items, None, False, base_tex, failures, geometry, "pin_restored")
            pin_restored = pin_item_of(restored_items)
            pin_tex_restored = pin_restored["texture"] if pin_restored else -1
            out["pin_geometry"]["restored_tex"] = pin_tex_restored
            out["pin_geometry"]["restored_sy"] = pin_restored["sy"] if pin_restored else -1
            if pin_tex_restored != pin_tex_unpinned:
                fail("pin_texture_restore")
            if not pin_restored or pin_restored["sy"] != PIN_FLIP_IMAGE_H - 15.0:
                fail("pin_flip_restore")

            def control_result(name, ok):
                out["controls"][name] = bool(ok)
                if not ok:
                    fail("control_" + name)

            # Hide window, then restore with a left click; no advance.
            hist_before = lib.history_len(g)
            cap_before = lib.capture_state(g)
            cx, cy = button_center(1)
            move(cx, cy)
            shown_items = len(draw())
            lib.click(g, cx, cy, 0)
            lib.step(g, 2)
            hidden_items = len(draw())
            control_result("hide", hidden_items < shown_items and lib.history_len(g) == hist_before)
            lib.click(g, 300.0, 300.0, 0)
            lib.step(g, 5)
            if len(draw()) <= hidden_items or lib.history_len(g) != hist_before:
                fail("hide_restore")
            if lib.capture_state(g) != cap_before:
                fail("hide_restore_capture")

            # Voice (handled; no advance at this point).
            hist_before = lib.history_len(g)
            cx, cy = button_center(2)
            move(cx, cy)
            lib.click(g, cx, cy, 0)
            lib.step(g, 2)
            control_result("voice", lib.history_len(g) == hist_before)

            # Backlog opens and closes with Escape.
            hist_before = lib.history_len(g)
            cx, cy = button_center(4)
            move(cx, cy)
            before_backlog = len(draw())
            lib.click(g, cx, cy, 0)
            lib.step(g, 15)
            open_backlog = len(draw())
            lib.tap(g, "Escape")
            lib.step(g, 10)
            control_result("backlog", open_backlog > before_backlog and lib.history_len(g) == hist_before)

            # Auto on, then cancel through the frontend command and clear its timer by advancing.
            hist_before = lib.history_len(g)
            cx, cy = button_center(5)
            move(cx, cy)
            lib.click(g, cx, cy, 0)
            auto_on = bool(lib.state(g).get("Auto"))
            lib.call(g, "ToggleAuto")
            lib.step(g, 3)
            auto_off = not bool(lib.state(g).get("Auto"))
            control_result("auto", auto_on and auto_off and lib.history_len(g) == hist_before)
            lib.click(g, 300.0, 300.0, 0)
            lib.step(g, 10)
            if not lib.capture_state(g):
                fail("capture_after_auto")

            # Skip button handled without advancing (or turns Skip on; cancel immediately).
            hist_before = lib.history_len(g)
            cx, cy = button_center(6)
            move(cx, cy)
            lib.pointer(g, 0, cx, cy, 0)
            lib.pointer(g, 1, cx, cy, 0)
            lib.pointer(g, 2, cx, cy, 0)
            skip_raw = bool(lib.state(g).get("Skip"))
            if skip_raw:
                lib.call(g, "ToggleSkip")
                lib.step(g, 2)
            skip_ok = lib.history_len(g) == hist_before and not bool(lib.state(g).get("Skip"))
            control_result("skip", skip_ok)
            if skip_raw:
                lib.click(g, 300.0, 300.0, 0)
                lib.step(g, 10)

            # Load opens the strict save-list screen; right click closes.
            hist_before = lib.history_len(g)
            cx, cy = button_center(9)
            move(cx, cy)
            lib.click(g, cx, cy, 0)
            lib.step(g, 40)
            load_items = draw()
            control_result("load", is_save_list_screen(load_items) and lib.history_len(g) == hist_before)
            lib.click(g, 300.0, 300.0, 1)
            lib.step(g, 45)

            # Config opens the config screen (backdrop + page column, no save rows); right click closes.
            hist_before = lib.history_len(g)
            cx, cy = button_center(10)
            move(cx, cy)
            lib.click(g, cx, cy, 0)
            lib.step(g, 40)
            cfg_items = draw()
            out["config_items"] = len(cfg_items)
            control_result("config", is_config_screen(cfg_items) and lib.history_len(g) == hist_before)
            lib.click(g, 300.0, 300.0, 1)
            lib.step(g, 45)

            # Prev/Next choice clicks must not advance the waiting message.
            for name, idx in (("prev", 3), ("next", 7)):
                hist_before = lib.history_len(g)
                cx, cy = button_center(idx)
                move(cx, cy)
                lib.click(g, cx, cy, 0)
                lib.step(g, 5)
                control_result(name, lib.history_len(g) == hist_before)
                if len(draw()) > 100:
                    lib.tap(g, "Escape")
                    lib.step(g, 10)
                lib.click(g, 300.0, 300.0, 1)
                lib.step(g, 5)

            out["ok"] = not failures
        finally:
            lib.lib.nexas_game_destroy(g)
    return finish(out)


def finish(out):
    print(json.dumps(out, sort_keys=True))
    return 0 if out["ok"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
