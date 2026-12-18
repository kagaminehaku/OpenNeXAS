"""Spoiler-free reload-state checks for BALDR SKY saves (disposable temp save dirs)."""
import argparse
import concurrent.futures
import copy
import ctypes as ct
import json
from pathlib import Path
import subprocess
import tempfile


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
    # Select only the longest scene entries; never print filenames, frame text or summaries.
    parsed = []
    for row in rows:
        parts = row.split("\t")
        parsed.append((parts[0], int(parts[1]), int(parts[2])))
    selected = sorted(parsed, key=lambda x: -x[2])[:max(0, min(args.entries, len(parsed)))]

    lib = ct.CDLL(str(args.build / "libnexas_core.dylib"))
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
        checks = mismatches = missing_field = field_mismatch = errors = 0
        with tempfile.TemporaryDirectory() as saves:
            try:
                if not call("Open", GameDir=str(game), SaveDir=saves)["Ok"]:
                    return checks, mismatches, missing_field, field_mismatch, 1
                if not call("Start", File=name, Function=function)["Ok"]:
                    return checks, mismatches, missing_field, field_mismatch, 1
                for _ in range(6000):
                    if checks >= args.checks:
                        break
                    wait = call("Run")
                    kind = wait["Kind"]
                    if kind == 0:
                        before = call("Frame", Skipping=False, BgmPlaying=True)
                        captured = call("Capture", AtChoice=False)
                        scene = captured.get("Scene", {}) if isinstance(captured, dict) else {}
                        has_field = "MessageEnd" in scene
                        if not has_field:
                            missing_field += 1
                        elif scene["MessageEnd"] != before["Message"]["End"]:
                            field_mismatch += 1
                        ok = call("Save", Slot=1, AtChoice=False).get("Ok") and call("Load", Slot=1).get("Ok")
                        if not ok:
                            errors += 1
                            continue
                        after = call("Frame", Skipping=False, BgmPlaying=True)
                        checks += 1
                        if before["Message"]["End"] != after["Message"]["End"]:
                            mismatches += 1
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
        return checks, mismatches, missing_field, field_mismatch, errors

    with concurrent.futures.ThreadPoolExecutor(args.jobs) as pool:
        results = list(pool.map(roundtrip_entry, selected))
    checks = sum(r[0] for r in results)
    mismatches = sum(r[1] for r in results)
    missing_field = sum(r[2] for r in results)
    field_mismatch = sum(r[3] for r in results)
    errors = sum(r[4] for r in results)
    print(f"message_end roundtrip: entries {len(selected)}, click saves {checks}, "
          f"mismatches {mismatches}, missing field {missing_field}, "
          f"capture/frame mismatches {field_mismatch}, errors {errors}")
    if checks == 0:
        raise SystemExit("No roundtrip checks")

    # From one save at a click wait, check legacy saves without the optional field and invalid values.
    legacy_ok = legacy_checked = invalid_rejected = invalid_checked = 0
    snapshot_kept = True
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
                    before = call("Frame", Skipping=False, BgmPlaying=True)
                    saved = call("Capture", AtChoice=False)
                    if saved:
                        break
                    raise SystemExit("Capture failed")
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
                raise SystemExit("No click wait reached")
            if "MessageEnd" not in saved.get("Scene", {}):
                raise SystemExit("Capture has no MessageEnd for BALDR")

            legacy = copy.deepcopy(saved)
            legacy["Scene"].pop("MessageEnd", None)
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
            for bad in (4, -1, "1", 1.5, None):
                invalid = copy.deepcopy(saved)
                invalid["Scene"]["MessageEnd"] = bad
                invalid_checked += 1
                rejected = call("Restore", Save=invalid).get("Ok") is False
                if rejected and state() == base:
                    invalid_rejected += 1
                else:
                    snapshot_kept = False
        finally:
            lib.nexas_engine_destroy(engine)
    print(f"backwards compatibility: legacy saves restored {legacy_ok}/{legacy_checked}")
    print(f"message_end validation: invalid rejected without state change {invalid_rejected}/{invalid_checked}")

    failed = (mismatches or missing_field or field_mismatch or errors or legacy_ok != legacy_checked or
              invalid_rejected != invalid_checked or not snapshot_kept)
    if failed:
        raise SystemExit("Reload state checks failed")


if __name__ == "__main__":
    main()
