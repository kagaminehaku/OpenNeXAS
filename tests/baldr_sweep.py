"""Sweep scene entries, then check selected media references via the core API on macOS."""
import argparse
import collections
import concurrent.futures
import ctypes as ct
import json
from pathlib import Path
import subprocess
import tempfile


def check_saves(call, rows):
    """Round-trip the first message of each entry in an isolated save directory."""
    for index, row in enumerate(rows):
        name, function = row.split("\t")[:2]
        if not call("Start", File=name, Function=int(function))["Ok"]:
            raise SystemExit(f"Scene {index}: API start failed")
        for _ in range(10000):
            wait = call("Run")
            frame = call("Frame", Skipping=False, BgmPlaying=True)
            kind = wait["Kind"]  # WaitKind in script_vm.h
            if kind == 0:
                if not call("Save", Slot=1, AtChoice=False)["Ok"]:
                    raise SystemExit(f"Scene {index}: save failed")
                call("Resume")
                call("Run")
                if not call("Load", Slot=1)["Ok"]:
                    raise SystemExit(f"Scene {index}: load failed")
                restored = call("Frame", Skipping=False, BgmPlaying=True)
                if (restored["Program"] != frame["Program"] or
                        restored["Message"]["Text"] != frame["Message"]["Text"] or
                        restored["BackgroundRow"] != frame["BackgroundRow"]):
                    raise SystemExit(f"Scene {index}: restored frame differs")
                break
            if kind == 3:
                raise SystemExit(f"Scene {index}: ended before a message")
            if kind == 2 and frame["Choices"]:
                call("Resume", Value=frame["Choices"][0]["Value"])
            elif kind == 4 and frame["Buttons"]:
                call("Resume", Value=frame["Buttons"][0])
            else:
                call("Resume")
        else:
            raise SystemExit(f"Scene {index}: API wait budget exhausted")
    print(f"Save/load: {len(rows)} first-message frames matched")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("game", type=Path)
    parser.add_argument("--build", type=Path, default=Path(__file__).resolve().parents[1] / "build/core")
    parser.add_argument("--jobs", type=int, default=5)
    parser.add_argument("--saves", action="store_true", help="also verify first-message save/load per entry")
    args = parser.parse_args()
    game = args.game.resolve()
    tools = args.build / "nexas_tools"
    runner = args.build / "nexas_run"
    rows = subprocess.check_output([tools, "scenes", game], text=True).splitlines()
    if not rows:
        raise SystemExit("No scene entries")

    def sweep(entry):
        index, row = entry
        name, function = row.split("\t")[:2]
        cmd = [runner, game, name, function, "10000", "--sweep", "--media"]
        try:
            result = subprocess.run(cmd, text=True, capture_output=True, check=True, timeout=120)
        except (subprocess.TimeoutExpired, subprocess.CalledProcessError) as error:
            raise SystemExit(f"Scene {index}: {type(error).__name__}") from None
        fields = result.stdout.rstrip("\n").split("\t")
        if fields[:3] != ["[sweep]", name, function] or len(fields) != 9:
            raise ValueError(f"Scene {index}: invalid sweep output")
        status, messages, choices, waits = fields[3:7]
        if status != "ended" and not status.startswith("left "):
            raise ValueError(f"Scene {index}: {status}")
        return status.split()[0], int(messages), int(choices), int(waits), set(result.stderr.splitlines())

    with concurrent.futures.ThreadPoolExecutor(args.jobs) as pool:
        results = list(pool.map(sweep, enumerate(rows)))
    status, messages, choices, waits, records = zip(*results)
    print(dict(collections.Counter(status)), "messages", sum(messages), "choices", sum(choices), "waits", sum(waits))
    refs = collections.defaultdict(set)
    for line in set.union(*records):
        key, _, value = line.partition("\t")
        refs[key].add(value)
    if not refs["Voice"] or not refs["Visual"]:
        raise SystemExit("Missing media trace; rebuild nexas_run")
    lib = ct.CDLL(str(args.build / "libnexas_core.dylib"))
    lib.nexas_engine_create.restype = ct.c_void_p
    lib.nexas_engine_call.argtypes = [ct.c_void_p, ct.c_char_p]
    lib.nexas_engine_call.restype = ct.c_char_p
    lib.nexas_engine_destroy.argtypes = [ct.c_void_p]
    lib.nexas_engine_destroy.restype = None
    lib.nexas_engine_rule_mask.argtypes = [ct.c_void_p, ct.c_int32, ct.POINTER(ct.c_void_p), ct.POINTER(ct.c_uint32)]
    lib.nexas_free.argtypes = [ct.c_void_p]
    lib.nexas_free.restype = None
    engine = lib.nexas_engine_create()

    def call(op, **kwargs):
        return json.loads(lib.nexas_engine_call(engine, json.dumps(dict(Op=op, **kwargs)).encode()))

    def rule(number):
        data, size = ct.c_void_p(), ct.c_uint32()
        if lib.nexas_engine_rule_mask(engine, int(number), ct.byref(data), ct.byref(size)) != 0:
            return False
        lib.nexas_free(data)
        return size.value > 0

    def piece_status(value):
        animation, name = value.split("\t", 1)
        result = call("PiecesAnim", File=name, Animation=int(animation))
        if not result or "Error" in result:
            raise SystemExit("PiecesAnim query failed")
        return result.get("Status", "ok" if result.get("Pieces") else "empty")

    with tempfile.TemporaryDirectory() as saves:
        try:
            if not call("Open", GameDir=str(game), SaveDir=saves)["Ok"]:
                raise SystemExit("Engine open failed")
            for label, lookup in [
                ("Voice", lambda name: call("Voice", Name=name)),
                ("Se", lambda name: call("SeFile", Name=name)),
                ("Bgm", lambda row: call("BgmFile", Row=int(row))),
                ("Visual", lambda row: call("Visual", Row=int(row))),
                ("PiecesAnim", None),
                ("Rule", rule),
            ]:
                if label == "PiecesAnim":
                    refs_p = refs.get(label, set())
                    statuses = {ref: piece_status(ref) for ref in refs_p}
                    missing = {ref for ref, status in statuses.items() if status == "missing"}
                    empty = {ref for ref, status in statuses.items() if status == "empty"}
                    invalid = {ref for ref, status in statuses.items() if status == "invalid"}
                    unresolved = {ref for ref, status in statuses.items() if status == "unresolved"}
                    affected_missing = sum(any(f"{label}\t{ref}" in scene for ref in missing) for scene in records)
                    affected_empty = sum(any(f"{label}\t{ref}" in scene for ref in empty) for scene in records)
                    print(f"{label}: {len(refs_p)} distinct, {len(missing)} missing, {len(empty)} empty, "
                          f"{len(invalid)} invalid, {len(unresolved)} unresolved; "
                          f"affected scenes: {affected_missing} missing, {affected_empty} empty")
                    continue
                missing = {ref for ref in refs[label] if not lookup(ref)}
                affected = sum(any(f"{label}\t{ref}" in scene for ref in missing) for scene in records)
                print(f"{label}: {len(refs[label])} distinct, {len(missing)} empty; affected scenes: {affected}")
            if args.saves:
                check_saves(call, rows)
        finally:
            lib.nexas_engine_destroy(engine)


if __name__ == "__main__":
    main()
