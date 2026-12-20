"""Dynamic regression for executed builtin IDs 0x195..0x285 under the sweep policy.

Reuses nexas_run --sweep with a per-entry NEXAS_STEPLOG in a temporary
directory. Only aggregate counts, IDs and argc values are ever printed;
raw logs, scene names and runner output stay private and are deleted.
"""
import argparse
import collections
import concurrent.futures
import os
from pathlib import Path
import subprocess
import tempfile

COMBAT_MIN = 0x195
COMBAT_MAX = 0x285
TAIL_MIN = 0x274  # numeric bucket boundary only; no ID mapping is assumed
WAITS = 10000
TIMEOUT = 120
# Difficulty default 2 effect: 0x1e9 +1 and 0x212 -6 calls (net -5).
EXPECTED = dict(entries=192, combat_entries=139, ids=148, calls=38837,
                tail_ids=11, tail_calls=7454,
                statuses={"ended": 73, "left": 119})


class Fail(Exception):
    pass


def print_details(counts, argc):
    for cid in sorted(counts):
        values = ",".join(str(v) for v in sorted(argc[cid]))
        print(f"0x{cid:03x} argc={values} calls={counts[cid]}")


def validate(entries, combat_entries, counts, argc, statuses, details=False):
    tail = {i: n for i, n in counts.items() if i >= TAIL_MIN}
    got = dict(entries=entries, combat_entries=combat_entries, ids=len(counts),
               calls=sum(counts.values()), tail_ids=len(tail),
               tail_calls=sum(tail.values()), statuses=dict(statuses))
    stable = all(len(v) == 1 for v in argc.values())
    if got != EXPECTED or not stable:
        if details:
            print_details(counts, argc)
        raise SystemExit(
            "combat regression failed: baseline mismatch "
            f"entries={entries} combat_entries={combat_entries} "
            f"ids={len(counts)} calls={got['calls']} "
            f"tail_ids={len(tail)} tail_calls={got['tail_calls']} "
            f"statuses={dict(sorted(statuses.items()))} stable_argc={stable}")
    return got


def find_tool(build, name):
    for suffix in ("", ".exe"):
        path = build / (name + suffix)
        if path.is_file():
            return path
    return None


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("game", type=Path)
    parser.add_argument("--build", type=Path,
                        default=Path(__file__).resolve().parents[1] / "build/core")
    parser.add_argument("--jobs", type=int, default=5)
    parser.add_argument("--details", action="store_true",
                        help="print sorted id/argc/call counts (numeric only)")
    args = parser.parse_args()
    if not 1 <= args.jobs <= 16:
        raise SystemExit("combat regression failed: jobs out of range")
    try:
        game = args.game.resolve()
    except (OSError, RuntimeError):
        raise SystemExit("combat regression failed: filesystem error") from None
    tools = find_tool(args.build, "nexas_tools")
    runner = find_tool(args.build, "nexas_run")
    if tools is None or runner is None:
        raise SystemExit("combat regression failed: missing tool")
    try:
        rows = subprocess.check_output(
            [tools, "scenes", game], text=True, encoding="utf-8",
            errors="strict", stderr=subprocess.DEVNULL,
            timeout=TIMEOUT).splitlines()
    except Exception:
        raise SystemExit("combat regression failed: scenes unavailable") from None
    entries = []
    for row in rows:
        if not row.strip():
            continue
        parts = row.split("\t")
        if len(parts) < 2:
            raise SystemExit("combat regression failed: bad scene list")
        entries.append((parts[0], parts[1]))

    def sweep(entry):
        index, (name, function) = entry
        logdir = root / str(index)
        try:
            logdir.mkdir(parents=True)
        except OSError:
            raise Fail("filesystem error") from None
        env_cmd = [runner, game, name, function, str(WAITS), "--sweep"]
        try:
            result = subprocess.run(env_cmd, text=True, encoding="utf-8",
                                    errors="strict", capture_output=True,
                                    timeout=TIMEOUT,
                                    env=dict(os.environ,
                                             NEXAS_STEPLOG=str(logdir)))
        except subprocess.TimeoutExpired:
            raise Fail("runner timeout") from None
        except Exception:
            raise Fail("runner failed") from None
        if result.returncode != 0:
            raise Fail("runner failed")
        fields = result.stdout.rstrip("\n").split("\t")
        if len(fields) != 9 or fields[:3] != ["[sweep]", name, function]:
            raise Fail("bad sweep output")
        raw_status = fields[3]
        parts_status = raw_status.split()
        if raw_status == "ended":
            status = "ended"
        elif raw_status.startswith("left ") and len(parts_status) == 2:
            status = "left"
        else:
            raise Fail("abnormal status")
        try:
            logs = sorted(logdir.glob("*.log"))
        except OSError:
            raise Fail("filesystem error") from None
        if not logs:
            raise Fail("missing log")
        counts, argc = collections.Counter(), collections.defaultdict(set)
        for log in logs:
            try:
                lines = log.read_text(encoding="utf-8", errors="strict").splitlines()
            except Exception:
                raise Fail("bad log") from None
            for line in lines:
                if not line.startswith("C "):
                    continue
                parts = line.split()
                try:
                    cid = int(parts[1], 16)
                    for tok in parts[2:]:
                        int(tok)
                except Exception:
                    raise Fail("bad log") from None
                if cid > COMBAT_MAX:
                    raise Fail("id out of range")
                if COMBAT_MIN <= cid <= COMBAT_MAX:
                    counts[cid] += 1
                    argc[cid].add(len(parts) - 2)
        return status, counts, argc

    try:
        with tempfile.TemporaryDirectory(prefix="baldr-combat-") as td:
            root = Path(td)
            with concurrent.futures.ThreadPoolExecutor(args.jobs) as pool:
                results = list(pool.map(sweep, enumerate(entries)))
    except Fail as error:
        raise SystemExit(f"combat regression failed: {error.args[0]}") from None
    except OSError:
        raise SystemExit("combat regression failed: filesystem error") from None
    except Exception:
        raise SystemExit("combat regression failed: worker failed") from None

    counts, argc, statuses = collections.Counter(), {}, collections.Counter()
    combat_entries = 0
    for status, per_entry, per_argc in results:
        statuses[status] += 1
        combat_entries += bool(per_entry)
        counts.update(per_entry)
        for cid, values in per_argc.items():
            argc.setdefault(cid, set()).update(values)
    got = validate(len(entries), combat_entries, counts, argc, statuses,
                   details=args.details)
    print(f"combat: entries={got['entries']} combat_entries={got['combat_entries']} "
          f"ids={got['ids']} calls={got['calls']} "
          f"tail_ids={got['tail_ids']} tail_calls={got['tail_calls']} "
          f"statuses={dict(sorted(statuses.items()))}")
    if args.details:
        print_details(counts, argc)


if __name__ == "__main__":
    main()
