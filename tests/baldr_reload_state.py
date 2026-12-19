"""Spoiler-free reload-state checks for BALDR SKY saves (disposable temp save dirs)."""
import argparse
from collections import Counter
import concurrent.futures
import copy
import ctypes as ct
import json
from pathlib import Path
import subprocess
import tempfile


class DrawItem(ct.Structure):
    _fields_ = [
        ("kind", ct.c_int32), ("texture", ct.c_int32), ("length", ct.c_int32), ("flags", ct.c_int32),
        ("sx", ct.c_float), ("sy", ct.c_float), ("sw", ct.c_float), ("sh", ct.c_float),
        ("x", ct.c_float), ("y", ct.c_float), ("w", ct.c_float), ("h", ct.c_float),
        ("opacity", ct.c_float), ("angle", ct.c_float), ("ox", ct.c_float), ("oy", ct.c_float),
        ("color", ct.c_uint32), ("color2", ct.c_uint32), ("color3", ct.c_uint32),
        ("outline", ct.c_float), ("clip_x", ct.c_float), ("clip_y", ct.c_float),
        ("clip_w", ct.c_float), ("clip_h", ct.c_float), ("aux", ct.c_int32), ("aux2", ct.c_int32),
        ("quad", ct.c_float * 8),
    ]


assert ct.sizeof(DrawItem) == 136


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("game", type=Path)
    parser.add_argument("--build", type=Path, default=Path(__file__).resolve().parents[1] / "build/core")
    parser.add_argument("--entries", type=int, default=12)
    parser.add_argument("--checks", type=int, default=80)
    parser.add_argument("--jobs", type=int, default=4)
    args = parser.parse_args()
    game = args.game.resolve()
    rows = subprocess.check_output([args.build / "nexas_tools", "scenes", game], text=True).splitlines()
    if not rows:
        raise SystemExit("No scene entries")
    parsed = []
    for row in rows:
        parts = row.split("\t")
        parsed.append((parts[0], int(parts[1]), int(parts[2])))
    selected = sorted(parsed, key=lambda x: -x[2])[:max(0, min(args.entries, len(parsed)))]

    lib = ct.CDLL(str(args.build / "libnexas_core.dylib"))
    lib.nexas_engine_create.argtypes = []
    lib.nexas_engine_create.restype = ct.c_void_p
    lib.nexas_engine_call.argtypes = [ct.c_void_p, ct.c_char_p]
    lib.nexas_engine_call.restype = ct.c_char_p
    lib.nexas_engine_destroy.argtypes = [ct.c_void_p]
    lib.nexas_engine_destroy.restype = None

    def make_call(engine):
        def call(op, **kwargs):
            return json.loads(lib.nexas_engine_call(engine, json.dumps(dict(Op=op, **kwargs)).encode()))
        return call

    def roundtrip_entry(entry):
        name, function, _ = entry
        engine = lib.nexas_engine_create()
        call = make_call(engine)
        checks = end_mismatch = shown_mismatch = missing_end = missing_shown = field_mismatch = errors = 0
        with tempfile.TemporaryDirectory() as saves:
            try:
                if not call("Open", GameDir=str(game), SaveDir=saves)["Ok"]:
                    return checks, end_mismatch, shown_mismatch, missing_end, missing_shown, field_mismatch, 1
                if not call("Start", File=name, Function=function)["Ok"]:
                    return checks, end_mismatch, shown_mismatch, missing_end, missing_shown, field_mismatch, 1
                for _ in range(6000):
                    if checks >= args.checks:
                        break
                    wait = call("Run")
                    kind = wait["Kind"]
                    if kind == 0:
                        before = call("Frame", Skipping=False, BgmPlaying=True)
                        captured = call("Capture", AtChoice=False)
                        scene = captured.get("Scene", {}) if isinstance(captured, dict) else {}
                        for key, frame_key, missing_name in (
                            ("MessageEnd", "End", "end"), ("MessageShownBefore", "ShownBefore", "shown")):
                            if key not in scene:
                                if missing_name == "end":
                                    missing_end += 1
                                else:
                                    missing_shown += 1
                            elif scene[key] != before["Message"].get(frame_key):
                                field_mismatch += 1
                        ok = call("Save", Slot=1, AtChoice=False).get("Ok") and call("Load", Slot=1).get("Ok")
                        if not ok:
                            errors += 1
                            continue
                        after = call("Frame", Skipping=False, BgmPlaying=True)
                        checks += 1
                        if before["Message"].get("End") != after["Message"].get("End"):
                            end_mismatch += 1
                        if before["Message"].get("ShownBefore") != after["Message"].get("ShownBefore"):
                            shown_mismatch += 1
                        if checks >= args.checks:
                            break
                        continue
                    if kind == 2:
                        frame = call("Frame", Skipping=False, BgmPlaying=True)
                        choices = frame.get("Choices", [])
                        if not choices:
                            break
                        call("Resume", Value=choices[0]["Value"])
                        continue
                    if kind == 3:
                        break
                    call("Resume")
            finally:
                lib.nexas_engine_destroy(engine)
        return checks, end_mismatch, shown_mismatch, missing_end, missing_shown, field_mismatch, errors

    with concurrent.futures.ThreadPoolExecutor(args.jobs) as pool:
        results = list(pool.map(roundtrip_entry, selected))
    checks = sum(r[0] for r in results)
    end_mismatch = sum(r[1] for r in results)
    shown_mismatch = sum(r[2] for r in results)
    missing_end = sum(r[3] for r in results)
    missing_shown = sum(r[4] for r in results)
    field_mismatch = sum(r[5] for r in results)
    errors = sum(r[6] for r in results)
    print(f"message reload roundtrip: entries {len(selected)}, click saves {checks}, "
          f"end mismatches {end_mismatch}, shown_before mismatches {shown_mismatch}, "
          f"missing end {missing_end}, missing shown {missing_shown}, "
          f"field mismatches {field_mismatch}, errors {errors}")
    if checks == 0:
        raise SystemExit("No roundtrip checks")

    legacy_ok = legacy_checked = invalid_rejected = invalid_checked = 0
    snapshot_kept = True
    if selected:
        name, function, _ = selected[0]
        engine = lib.nexas_engine_create()
        call = make_call(engine)
        with tempfile.TemporaryDirectory() as saves:
            try:
                if not call("Open", GameDir=str(game), SaveDir=saves)["Ok"] or not call("Start", File=name, Function=function)["Ok"]:
                    raise SystemExit("Reload setup failed")
                saved = None
                before = None
                for _ in range(6000):
                    wait = call("Run")
                    kind = wait["Kind"]
                    if kind == 0:
                        candidate_before = call("Frame", Skipping=False, BgmPlaying=True)
                        if candidate_before["Message"].get("ShownBefore", 0) > 0:
                            candidate_saved = call("Capture", AtChoice=False)
                            if candidate_saved:
                                before = candidate_before
                                saved = candidate_saved
                                break
                        call("Resume")
                        continue
                    if kind == 2:
                        frame = call("Frame", Skipping=False, BgmPlaying=True)
                        choices = frame.get("Choices", [])
                        if not choices:
                            break
                        call("Resume", Value=choices[0]["Value"])
                        continue
                    if kind == 3:
                        break
                    call("Resume")
                if not saved:
                    raise SystemExit("No appended click wait reached")
                scene = saved.get("Scene", {})
                if "MessageEnd" not in scene or "MessageShownBefore" not in scene:
                    raise SystemExit("Capture lacks BALDR message state")

                legacy = copy.deepcopy(saved)
                legacy["Scene"].pop("MessageEnd", None)
                legacy["Scene"].pop("MessageShownBefore", None)
                legacy_checked += 1
                if call("Restore", Save=legacy).get("Ok"):
                    after = call("Frame", Skipping=False, BgmPlaying=True)
                    if (after.get("Program") == before.get("Program") and
                            after.get("Message", {}).get("Text") == before.get("Message", {}).get("Text") and
                            after.get("BackgroundRow") == before.get("BackgroundRow")):
                        legacy_ok += 1

                def state():
                    c = call("Capture", AtChoice=False)
                    return {"Vm": c.get("Vm"), "Scene": c.get("Scene")}

                base = state()
                bad_cases = [("MessageEnd", v) for v in (4, -1, "1", 1.5, None)]
                text_len = len(before["Message"].get("Text", ""))
                bad_cases += [("MessageShownBefore", v) for v in (-1, text_len + 1, "1", 1.5, None)]
                for field, bad in bad_cases:
                    invalid = copy.deepcopy(saved)
                    invalid["Scene"][field] = bad
                    invalid_checked += 1
                    rejected = call("Restore", Save=invalid).get("Ok") is False
                    if rejected and state() == base:
                        invalid_rejected += 1
                    else:
                        snapshot_kept = False
            finally:
                lib.nexas_engine_destroy(engine)
    print(f"backwards compatibility: legacy saves restored {legacy_ok}/{legacy_checked}")
    print(f"message state validation: invalid rejected without state change {invalid_rejected}/{invalid_checked}")

    # Numeric Game check: an already-drawn prefix must remain drawn after LoadSlot.
    game_ok = False
    game_result = "not run"
    lib.nexas_game_create.argtypes = []
    lib.nexas_game_create.restype = ct.c_void_p
    lib.nexas_game_call.argtypes = [ct.c_void_p, ct.c_char_p]
    lib.nexas_game_call.restype = ct.c_char_p
    lib.nexas_game_destroy.argtypes = [ct.c_void_p]
    lib.nexas_game_destroy.restype = None
    lib.nexas_game_open.argtypes = [ct.c_void_p, ct.c_char_p, ct.c_char_p, ct.c_char_p]
    lib.nexas_game_open.restype = ct.c_int
    lib.nexas_game_step.argtypes = [ct.c_void_p, ct.c_int32]
    lib.nexas_game_step.restype = ct.c_int
    lib.nexas_game_pointer.argtypes = [ct.c_void_p, ct.c_int32, ct.c_float, ct.c_float, ct.c_int32]
    lib.nexas_game_pointer.restype = None
    lib.nexas_game_events.argtypes = [ct.c_void_p]
    lib.nexas_game_events.restype = ct.c_char_p
    lib.nexas_game_draw.argtypes = [ct.c_void_p, ct.POINTER(ct.POINTER(ct.c_uint8)),
                                    ct.POINTER(ct.POINTER(ct.c_char)), ct.POINTER(ct.c_int32)]
    lib.nexas_game_draw.restype = ct.c_int32
    if selected:
        name, function, _ = selected[0]
        player = lib.nexas_game_create()

        def gcall(op, **kwargs):
            return json.loads(lib.nexas_game_call(player, json.dumps(dict(Op=op, **kwargs)).encode()))

        def draw_info():
            items = ct.POINTER(ct.c_uint8)()
            strings = ct.POINTER(ct.c_char)()
            size = ct.c_int32()
            count = lib.nexas_game_draw(player, ct.byref(items), ct.byref(strings), ct.byref(size))
            arr = ct.cast(items, ct.POINTER(DrawItem))
            blob = ct.string_at(strings, size.value) if size.value > 0 and strings else b""
            lengths = []
            texts = []
            for i in range(count):
                item = arr[i]
                if item.kind == 2:
                    lengths.append(item.length)
                    start = item.texture
                    end = start + item.length
                    if start >= 0 and item.length >= 0 and end <= len(blob):
                        texts.append(blob[start:end])
            lengths.sort()
            return lengths, sum(lengths), texts

        def click():
            for action in (0, 1, 2):
                lib.nexas_game_pointer(player, action, ct.c_float(400), ct.c_float(540), 0)

        with tempfile.TemporaryDirectory() as saves:
            try:
                if lib.nexas_game_open(player, bytes(game), saves.encode(),
                                       bytes(Path(saves) / "settings.json")) == 0 and \
                        gcall("StartScript", File=name, Function=function).get("Ok"):
                    found = False
                    for tick in range(30000):
                        lib.nexas_game_step(player, 16)
                        lib.nexas_game_events(player)
                        state_json = gcall("State")
                        frame = gcall("Frame", Skipping=False, BgmPlaying=True)
                        message = frame.get("Message", {})
                        if (state_json.get("CanSave") and message.get("ShownBefore", 0) > 0 and
                                message.get("End") == 0 and message.get("Text")):
                            full_bytes = message.get("Text", "").replace("\n", "").encode()
                            _, _, texts = draw_info()
                            if full_bytes and full_bytes in b"".join(texts):
                                found = True
                                break
                        if tick % 18 == 17:
                            click()
                    if found:
                        before_shown = message.get("ShownBefore")
                        full_bytes = message.get("Text", "").replace("\n", "").encode()
                        prefix_bytes = message.get("Text", "")[:before_shown].replace("\n", "").encode()
                        _, before_total, _ = draw_info()
                        saved_ok = gcall("SaveSlot", Slot=1).get("Ok")
                        loaded_ok = gcall("LoadSlot", Slot=1).get("Ok")
                        loaded = gcall("Frame", Skipping=False, BgmPlaying=True)
                        after_shown = loaded.get("Message", {}).get("ShownBefore")
                        _, immediate_total, immediate_texts = draw_info()
                        prefix_present = bool(prefix_bytes) and prefix_bytes in b"".join(immediate_texts)
                        deadline = 180
                        frames = 0
                        full_present = bool(full_bytes) and full_bytes in b"".join(immediate_texts)
                        while frames < deadline and not full_present:
                            lib.nexas_game_step(player, 16)
                            lib.nexas_game_events(player)
                            frames += 1
                            _, _, texts = draw_info()
                            full_present = bool(full_bytes) and full_bytes in b"".join(texts)
                        full_redrawn = full_present and frames <= deadline
                        game_result = (f"before shown {before_shown}/draw {before_total}, "
                                       f"after shown {after_shown}/draw {immediate_total}, "
                                       f"prefix bytes {len(prefix_bytes)} present {prefix_present}, "
                                       f"full redraw frames {frames}/{deadline} {full_redrawn}")
                        game_ok = bool(saved_ok and loaded_ok and before_shown == after_shown and
                                       prefix_present and full_redrawn)
                    else:
                        game_result = "appended click wait not reached"
                else:
                    game_result = "game open failed"
            finally:
                lib.nexas_game_destroy(player)
    print(f"game prefix reload: {game_result}")

    # Numeric Game check: tiled layers (0x06b) keep their repetitions across SaveSlot/LoadSlot.
    tile_ok = False
    tile_result = "not run"
    if selected:
        calls_rows = subprocess.check_output(
            [args.build / "nexas_tools", "calls", game, "0x6b", "100000"], text=True).splitlines()
        tile_groups = []
        seen_tile_groups = set()
        for row in calls_rows:
            parts = row.split()
            if len(parts) >= 2 and (parts[0], parts[1]) not in seen_tile_groups:
                seen_tile_groups.add((parts[0], parts[1]))
                tile_groups.append((parts[0], parts[1]))

        def sprite_counts(game_player):
            items = ct.POINTER(ct.c_uint8)()
            strings = ct.POINTER(ct.c_char)()
            size = ct.c_int32()
            count = lib.nexas_game_draw(game_player, ct.byref(items), ct.byref(strings), ct.byref(size))
            arr = ct.cast(items, ct.POINTER(DrawItem))
            textures = Counter()
            sprites = 0
            for i in range(count):
                item = arr[i]
                if item.kind == 0:
                    sprites += 1
                    textures[item.texture] += 1
            return sprites, (max(textures.values()) if textures else 0)

        for group_file, group_function in tile_groups[:3]:
            tile_player = lib.nexas_game_create()

            def tile_gcall(op, **kwargs):
                return json.loads(lib.nexas_game_call(
                    tile_player, json.dumps(dict(Op=op, **kwargs)).encode()))

            def tile_click():
                for action in (0, 1, 2):
                    lib.nexas_game_pointer(tile_player, action, ct.c_float(400), ct.c_float(540), 0)

            found_tile = False
            try:
                with tempfile.TemporaryDirectory() as saves:
                    if lib.nexas_game_open(tile_player, bytes(game), saves.encode(),
                                           bytes(Path(saves) / "settings.json")) == 0 and \
                            tile_gcall("StartScript", File=group_file, Function=group_function).get("Ok"):
                        prev_sig = None
                        stable = 0
                        for tick in range(20000):
                            lib.nexas_game_step(tile_player, 16)
                            lib.nexas_game_events(tile_player)
                            if tick % 18 == 17:
                                tile_click()
                            if tick % 30 != 0:
                                continue
                            state_json = tile_gcall("State")
                            frame = tile_gcall("Frame", Skipping=False, BgmPlaying=True)
                            message = frame.get("Message", {})
                            sprites, top = sprite_counts(tile_player)
                            sig = (sprites, message.get("End"), message.get("ShownBefore"),
                                   len(frame.get("Images", [])))
                            stable = stable + 1 if sig == prev_sig else 0
                            prev_sig = sig
                            if not (state_json.get("CanSave") and message.get("End") == 0 and
                                    message.get("Text") and sprites >= 40 and top >= 100 and stable >= 1):
                                continue
                            capture = tile_gcall("Capture", AtChoice=False)
                            images = capture.get("Scene", {}).get("Images", {}) \
                                if isinstance(capture, dict) else {}
                            tiled_ids = sorted(int(k) for k, v in images.items()
                                               if v.get("TileX") is True or v.get("TileY") is True)
                            saved_ok = tile_gcall("SaveSlot", Slot=1).get("Ok")
                            loaded_ok = tile_gcall("LoadSlot", Slot=1).get("Ok")
                            after_sprites, after_top = sprite_counts(tile_player)
                            for _ in range(10):
                                lib.nexas_game_step(tile_player, 16)
                                lib.nexas_game_events(tile_player)
                            _, step_top = sprite_counts(tile_player)
                            legacy_tile_ok = False
                            legacy = copy.deepcopy(capture)
                            for lay in legacy.get("Scene", {}).get("Images", {}).values():
                                lay.pop("TileX", None)
                                lay.pop("TileY", None)
                            if tile_gcall("Restore", Save=legacy).get("Ok"):
                                restored = tile_gcall("Capture", AtChoice=False) \
                                    .get("Scene", {}).get("Images", {})
                                legacy_tile_ok = all(
                                    "TileX" not in v and "TileY" not in v for v in restored.values())
                            invalid_tile_ok = 0
                            if tiled_ids:
                                for bad in (1, "1", None):
                                    invalid = copy.deepcopy(capture)
                                    invalid["Scene"]["Images"][str(tiled_ids[0])]["TileX"] = bad
                                    if tile_gcall("Restore", Save=invalid).get("Ok"):
                                        restored = tile_gcall("Capture", AtChoice=False) \
                                            .get("Scene", {}).get("Images", {})
                                        if restored.get(str(tiled_ids[0]), {}).get("TileX") is not True:
                                            invalid_tile_ok += 1
                            tile_ok = bool(saved_ok and loaded_ok and tiled_ids and
                                           abs(after_sprites - sprites) <= 2 and after_top == top and
                                           step_top == top and legacy_tile_ok and invalid_tile_ok == 3)
                            tile_result = (f"tiled layers {len(tiled_ids)}, sprites "
                                           f"{sprites}->{after_sprites} (step10 top {step_top}/{top}), "
                                           f"legacy {legacy_tile_ok}, invalid {invalid_tile_ok}/3")
                            found_tile = True
                            break
            finally:
                lib.nexas_game_destroy(tile_player)
            if found_tile:
                break
    print(f"game tile reload: {tile_result}")

    failed = (end_mismatch or shown_mismatch or missing_end or missing_shown or field_mismatch or errors or
              legacy_ok != legacy_checked or invalid_rejected != invalid_checked or not snapshot_kept or not game_ok
              or not tile_ok)
    if failed:
        raise SystemExit("Reload state checks failed")


if __name__ == "__main__":
    main()
