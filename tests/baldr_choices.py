"""Replay each first-path choice from disk and compare the next wait for every option."""
from concurrent.futures import ThreadPoolExecutor
import ctypes as ct
import json
from pathlib import Path
import subprocess
import sys
import tempfile


def main():
    game = Path(sys.argv[1]).resolve()
    build = Path(__file__).resolve().parents[1] / "build/core"
    rows = subprocess.check_output([build / "nexas_tools", "scenes", game], text=True).splitlines()

    def candidate(row):
        file, fn = row.split("\t")[:2]
        run = subprocess.run([build / "nexas_run", game, file, fn, "10000", "--sweep"],
                             text=True, capture_output=True, timeout=120)
        fields = run.stdout.split("\t")
        if run.returncode or len(fields) != 9 or fields[3].split()[0] not in ("ended", "left"):
            raise SystemExit("Scene sweep failed")
        return file, int(fn), int(fields[5]), int(fields[6])

    with ThreadPoolExecutor(5) as pool:
        candidates = [row for row in pool.map(candidate, rows) if row[2]]
    lib = ct.CDLL(str(build / "libnexas_core.dylib"))
    lib.nexas_engine_create.restype = ct.c_void_p
    lib.nexas_engine_call.restype = ct.c_char_p
    lib.nexas_engine_destroy.restype = None
    engine = ct.c_void_p(lib.nexas_engine_create())

    def call(op, **kwargs):
        return json.loads(lib.nexas_engine_call(engine, json.dumps(dict(Op=op, **kwargs)).encode()))

    def frame():
        return call("Frame", Skipping=False, BgmPlaying=True)

    def take(value):
        call("Resume", Value=value)
        w = call("Run")
        f = frame()
        return w["Kind"], w["Program"], f["BackgroundRow"], f["Message"]["Text"], f["Choices"]

    count = options = 0
    with tempfile.TemporaryDirectory() as saves:
        try:
            if not call("Open", GameDir=str(game), SaveDir=saves)["Ok"]:
                raise SystemExit("Could not open game")
            for file, fn, expected, budget in candidates:
                if not call("Start", File=file, Function=fn)["Ok"]:
                    raise SystemExit("Could not start choice test")
                for _ in range(budget):
                    kind = call("Run")["Kind"]
                    if kind == 3:
                        break
                    if kind == 4:
                        call("Resume", Value=frame()["Buttons"][0])
                    elif kind == 2:
                        choices = frame()["Choices"]
                        if not choices or not call("Save", Slot=1, AtChoice=True)["Ok"]:
                            raise SystemExit("Missing choice list or failed save")

                        def reload():
                            loaded = call("Load", Slot=1)
                            if not loaded["Ok"] or not loaded["AtChoice"] or frame()["Choices"] != choices:
                                raise SystemExit("Choice values or labels changed on reload")

                        for choice in choices:
                            result = take(choice["Value"])
                            reload()
                            if take(choice["Value"]) != result:
                                raise SystemExit("Different continuation after choice reload")
                            reload()
                            options += 1
                        count += 1
                        expected -= 1
                        if not expected:
                            break
                        call("Resume", Value=choices[0]["Value"])
                    else:
                        call("Resume")
                if expected:
                    raise SystemExit("Choice count differed from the scene sweep")
        finally:
            lib.nexas_engine_destroy(engine)
    if not count:
        raise SystemExit("No choices exercised")
    print(f"{len(candidates)} entries, {count} choice saves, {options} option continuations matched")


if __name__ == "__main__":
    main()
