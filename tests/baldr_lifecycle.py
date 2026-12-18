"""Spoiler-free player API regression checks, using a disposable macOS save directory."""
import argparse
import ctypes as ct
import json
from pathlib import Path
import resource
import signal
import subprocess
import tempfile


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("game", type=Path)
    parser.add_argument("--build", type=Path, default=Path(__file__).resolve().parents[1] / "build/core")
    args = parser.parse_args()
    game = args.game.resolve()
    rows = subprocess.check_output([args.build / "nexas_tools", "scenes", game], text=True).splitlines()
    # Use an entry with plenty of dialogue. Never print filenames, frame text or slot summaries.
    name, function, *_ = max((r.split("\t") for r in rows), key=lambda row: int(row[2]))
    lib = ct.CDLL(str(args.build / "libnexas_core.dylib"))
    lib.nexas_game_create.restype = ct.c_void_p
    lib.nexas_game_call.restype = ct.c_char_p
    lib.nexas_game_destroy.restype = None
    lib.nexas_game_pointer.restype = None
    lib.nexas_game_events.restype = ct.c_char_p
    player = ct.c_void_p(lib.nexas_game_create())
    failures = []

    def call(op, **params):
        return json.loads(lib.nexas_game_call(player, json.dumps(dict(Op=op, **params)).encode()))

    def check(label, result):
        print("PASS" if result else "FAIL", label)
        if not result:
            failures.append(label)

    def snapshot():
        data = call("Capture", AtChoice=False)
        if not data:
            return None
        return data["Vm"], data["Scene"], call("State")["CanSave"]

    with tempfile.TemporaryDirectory() as tmp:
        try:
            if lib.nexas_game_open(player, bytes(game), tmp.encode(), bytes(Path(tmp) / "settings.json")):
                raise SystemExit("Game open failed")
            check("boot save rejected", not call("State")["CanSave"] and
                  call("SaveSlot", Slot=1)["Ok"] is False and not call("SaveInfo", Slot=1))
            if not call("StartScript", File=name, Function=int(function))["Ok"]:
                raise SystemExit("Scene start failed")
            for tick in range(3000):
                if lib.nexas_game_step(player, 16):
                    raise SystemExit("Player step failed")
                lib.nexas_game_events(player)
                if call("State")["CanSave"] and call("History"):
                    break
                if tick % 30 == 29:
                    for action in (0, 1, 2):
                        lib.nexas_game_pointer(player, action, ct.c_float(400), ct.c_float(300), 0)
            else:
                raise SystemExit("No message wait reached")
            check("save and read metadata", call("SaveSlot", Slot=1)["Ok"] and bool(call("SaveInfo", Slot=1)))
            check("overwrite existing slot", call("SaveSlot", Slot=1)["Ok"])
            # Force a short write inside this test process, never against a user's saves.
            def files():
                return {f.name: f.read_bytes() for f in Path(tmp).iterdir() if f.is_file()}

            old_files = files()
            limits = resource.getrlimit(resource.RLIMIT_FSIZE)
            handler = signal.signal(signal.SIGXFSZ, signal.SIG_IGN)
            try:
                resource.setrlimit(resource.RLIMIT_FSIZE, (1, limits[1]))
                interrupted = call("Save", Slot=1, AtChoice=False)
            finally:
                resource.setrlimit(resource.RLIMIT_FSIZE, limits)
                signal.signal(signal.SIGXFSZ, handler)
            check("interrupted write preserved saves", interrupted["Ok"] is False and files() == old_files)
            saved = call("Capture")
            for label, op, params in [
                ("empty slot", "LoadSlot", dict(Slot=2)),
                ("missing script", "StartScript", dict(File="__missing__.bin", Function=0)),
                ("missing function", "StartScript", dict(File=name, Function=2147483647)),
                ("missing scene data", "Restore", dict(Save={"Vm": saved["Vm"]})),
                ("invalid audio channel", "Restore", dict(Save=dict(saved, Scene=dict(
                    saved["Scene"], LoopingSe={"invalid": {"Name": "", "Volume": 0}})))),
                ("missing user function", "Restore", dict(Save=dict(saved, Vm=dict(
                    saved["Vm"], UserCalls=[dict(Owner=name, Uid=2147483647, Pc=0)], Vars={})))),
                ("invalid program counter", "Restore", dict(Save=dict(saved, Vm=dict(saved["Vm"], Pc=-1)))),
            ]:
                before = snapshot()
                rejected = call(op, **params)["Ok"] is False
                check(label + " rejected without changing play", rejected and before and snapshot() == before)
                if not call("LoadSlot", Slot=1)["Ok"] or not call("State")["CanSave"]:
                    raise SystemExit("Could not reload the valid save")
        finally:
            lib.nexas_game_destroy(player)
    if failures:
        raise SystemExit(f"{len(failures)} failed checks")


if __name__ == "__main__":
    main()
