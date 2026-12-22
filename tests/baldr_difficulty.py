"""Player-layer regression for the BALDR SKY combat difficulty pair.

Drives the real Game/C API (libnexas_core) with fresh temporary save and
settings directories: opens the game, enables the DebugLog trace, clicks
through the title into the story, and checks that the difficulty getter
(Steam builtin 0x1e9) executes in the boot flow and that the builtin call
right after it carries difficulty-dependent arguments for settings option
660 (absent = exe default 2, explicit 0/2, and non-default 4). Also checks
that opening/playing writes nothing to the settings file until the
SaveSettings op, and that the saved option round-trips (absent stays
absent). Only aggregate counts and numeric call arguments are printed;
the trace and all game output stay in the temporary directory.
"""
import argparse
import ctypes
import json
import os
import pathlib
import sys
import tempfile

STEPS = 30000
GETTER = 0x1E9
NEXT = 0x211


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("game", type=pathlib.Path)
    parser.add_argument("--build", type=pathlib.Path,
                        default=pathlib.Path(__file__).resolve().parents[1] / "build/core")
    parser.add_argument("--steps", type=int, default=STEPS)
    args = parser.parse_args()

    libpath = args.build / "libnexas_core.dylib"
    if not libpath.is_file():
        raise SystemExit("difficulty regression failed: missing libnexas_core.dylib")
    try:
        lib = ctypes.CDLL(str(libpath))
    except Exception:
        raise SystemExit("difficulty regression failed: library load") from None
    lib.nexas_game_create.restype = ctypes.c_void_p
    lib.nexas_game_open.argtypes = [ctypes.c_void_p, ctypes.c_char_p,
                                    ctypes.c_char_p, ctypes.c_char_p]
    lib.nexas_game_open.restype = ctypes.c_int
    lib.nexas_game_call.argtypes = [ctypes.c_void_p, ctypes.c_char_p]
    lib.nexas_game_call.restype = ctypes.c_char_p
    lib.nexas_game_step.argtypes = [ctypes.c_void_p, ctypes.c_int]
    lib.nexas_game_step.restype = ctypes.c_int
    lib.nexas_game_pointer.argtypes = [ctypes.c_void_p, ctypes.c_int,
                                       ctypes.c_float, ctypes.c_float, ctypes.c_int]
    lib.nexas_game_destroy.argtypes = [ctypes.c_void_p]

    game = str(args.game.resolve())

    def run_case(label, settings_obj, expect_saved, expect_tail):
        with tempfile.TemporaryDirectory(prefix="baldr-difficulty-") as td:
            td = pathlib.Path(td)
            saves = td / "saves"
            saves.mkdir()
            setp = td / "settings.json"
            logp = td / "debug.log"
            written = json.dumps(settings_obj).encode()
            setp.write_bytes(written)
            state = ""
            file_before = None
            rc = -1
            g = lib.nexas_game_create()
            # Suppress native stdout+stderr for open/run/destroy alike.
            # Flush Python's own buffers first so nothing buffered can be
            # dumped after the fds are restored.
            sys.stdout.flush()
            sys.stderr.flush()
            saved_out, saved_err = os.dup(1), os.dup(2)
            devnull = os.open(os.devnull, os.O_WRONLY)
            os.dup2(devnull, 1)
            os.dup2(devnull, 2)
            try:
                rc = lib.nexas_game_open(g, game.encode(), str(saves).encode(),
                                         str(setp).encode())

                def call(obj):
                    r = lib.nexas_game_call(g, json.dumps(obj).encode())
                    return r.decode(errors="replace") if r else ""

                if rc == 0:
                    call({"Op": "DebugLog", "Path": str(logp)})
                    for step in range(args.steps):
                        lib.nexas_game_step(g, 16)
                        if step % 16 == 15:
                            for t in (0, 1, 2):
                                lib.nexas_game_pointer(g, t, 400.0, 235.0, 0)
                    call({"Op": "DebugLog", "Path": ""})
                state = call({"Op": "State"}) if rc == 0 else ""
                file_before = setp.read_bytes() if setp.exists() else None
                if rc == 0:
                    call({"Op": "SaveSettings"})
            finally:
                try:
                    lib.nexas_game_destroy(g)
                finally:
                    sys.stdout.flush()
                    sys.stderr.flush()
                    os.dup2(saved_out, 1)
                    os.dup2(saved_err, 2)
                    os.close(saved_out)
                    os.close(saved_err)
                    os.close(devnull)
            saved = None
            if setp.exists():
                try:
                    saved = json.loads(setp.read_text()).get("Options", {}).get("660", "<absent>")
                except Exception:
                    saved = "<unreadable>"
            seq = []
            if logp.exists():
                for line in logp.read_text(errors="replace").splitlines():
                    if line.startswith("C "):
                        parts = line.split()
                        if len(parts) > 1:
                            try:
                                seq.append((int(parts[1], 16),
                                            tuple(int(x) for x in parts[2:])))
                            except ValueError:
                                pass
            getters = [i for i, (cid, _) in enumerate(seq) if cid == GETTER]
            tail = None
            if getters and getters[0] + 1 < len(seq):
                nid, nargs = seq[getters[0] + 1]
                if nid == NEXT and len(nargs) >= 2:
                    tail = nargs[-2:]
            try:
                can_save = json.loads(state).get("CanSave") is True
            except Exception:
                can_save = False
            ok = (rc == 0 and can_save and len(getters) >= 1
                  and tail == expect_tail and file_before == written
                  and saved == expect_saved)
            print(f"{label}: rc={rc} calls={len(seq)} getter={len(getters)} "
                  f"next_tail={tail} saved660={saved} "
                  f"no_write_before_save={file_before == written} "
                  f"can_save={can_save} {'ok' if ok else 'FAIL'}")
            if not ok:
                raise SystemExit(f"difficulty regression failed: {label}")

    run_case("default", {}, "<absent>", (1, 100))
    run_case("opt0", {"Options": {"660": 0}}, 0, (1, 100))
    run_case("opt2", {"Options": {"660": 2}}, 2, (1, 100))
    run_case("opt4", {"Options": {"660": 4}}, 4, (2, 140))
    print("difficulty player-layer regression passed")


if __name__ == "__main__":
    try:
        main()
    except SystemExit:
        raise
    except Exception:
        raise SystemExit("difficulty regression failed") from None
