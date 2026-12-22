"""Dynamic regression for executed builtin IDs 0x195..0x285 under the sweep policy.

Reuses nexas_run --sweep with a per-entry NEXAS_STEPLOG in a temporary
directory. Only aggregate counts, IDs, argc values and numeric argument
fingerprints are ever printed; raw logs, scene names and runner output stay
private and are deleted.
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

# Verified Dive1 secondary-dispatch segment for the focused checks below.
# Dispatcher 0x41bce4 subtracts 0x193 (add eax, 0xfffffe6d), bounds eax by 0xde,
# and jumps through table 0x41d6b8. Steam 0x1e5..0x1ee align locally with Dive1
# 0x1d8..0x1e1 (argc 0,1,1,1,0,2,4,0,1,1), anchored by difficulty 0x1e8/0x1e9 ->
# Dive1 0x1db/0x1dc (table slots 0x48/0x49, 0x41d7d8/0x41d7dc; handlers
# 0x41c201/0x41c219; 0x587260/0x587270 store/read [0x76d43c]; 1 static setter
# site, 0 dynamic calls; 995 static getter sites, 331 dynamic calls):
#   0x1e6 -> 0x1d9 handler 0x41c1d7 stores arg in [0x76e1cc]; gate 0x41df20
#           reads it at 0x41df4b (arg != 0 requires zero); args observed 0/1.
#   0x1e7 -> 0x1da handler 0x41c1e9 -> 0x587220 sets wait 0x100000, stores arg
#           in [0x76f6ec], and opens screen 0x200000 via 0x5be5b0 -> 0x4c6210
#           (vtable 0x6f6d5c) which indexes records by [0x76f6ec].
#   0x1ea -> 0x1dd handler 0x41c228 (2 args) -> 0x5871c0 -> 0x506650 sets
#           [0x76b6dc]=arg0 (kind) and creates the manager at [0x76b794]; shipped
#           scripts pass (0, -1) -> kind 0 ctor 0x51ca70 (vtable 0x6fb9ac).
# These are execution/arity/argument observations only; no flags are wired and
# no gameplay outcome is asserted.
SEGMENT_CALLS = {0x1e6: 178, 0x1e7: 357, 0x1e8: 0, 0x1e9: 331, 0x1ea: 120}
SEGMENT_ARGC = {0x1e6: {1}, 0x1e7: {1}, 0x1e8: {1}, 0x1e9: {0}, 0x1ea: {2}}
SEGMENT_ARGS = {
    0x1e6: collections.Counter({(0,): 103, (1,): 75}),
    0x1e9: collections.Counter({(): 331}),
    0x1ea: collections.Counter({(0, -1): 120}),
}
# 0x1e7 result request: calls, distinct, min, max, sum, xor of its 1-arg values.
SEGMENT_RESULT_SIG = (357, 357, 4, 378, 68192, 58)


class Fail(Exception):
    pass


def print_details(counts, argc):
    for cid in sorted(counts):
        values = ",".join(str(v) for v in sorted(argc[cid]))
        print(f"0x{cid:03x} argc={values} calls={counts[cid]}")


def print_segment(counts, argc, observed):
    for cid in sorted(SEGMENT_CALLS):
        obs = observed.get(cid, collections.Counter())
        values = ",".join(str(v) for v in sorted(argc.get(cid, ())))
        arg_sum = sum(sum(a) * n for a, n in obs.items())
        vals = [a[0] for a in obs for _ in range(obs[a]) if len(a) == 1]
        extra = ""
        if cid == 0x1e7 and vals:
            x = 0
            for v in vals:
                x ^= v
            extra = (f" distinct={len(set(vals))} min={min(vals)} "
                     f"max={max(vals)} sum={sum(vals)} xor={x}")
        print(f"segment 0x{cid:03x} argc={values} calls={counts.get(cid, 0)} "
              f"args_distinct={len(obs)} arg_sum={arg_sum}{extra}")


def segment_drift(counts, argc, observed):
    for cid in sorted(SEGMENT_CALLS):
        want_calls = SEGMENT_CALLS[cid]
        actual_calls = counts.get(cid, 0)
        want_argc = SEGMENT_ARGC[cid]
        actual_argc = set(argc.get(cid, ()))
        obs = observed.get(cid, collections.Counter())
        if actual_calls != want_calls or (actual_calls and actual_argc != want_argc):
            return (f"id=0x{cid:03x} calls={actual_calls} want={want_calls} "
                    f"argc={sorted(actual_argc)} want_argc={sorted(want_argc)}")
        if not actual_calls:
            if actual_argc or obs:
                return f"id=0x{cid:03x} unexpected dynamic observation"
            continue
        if sum(obs.values()) != actual_calls:
            return (f"id=0x{cid:03x} observed={sum(obs.values())} "
                    f"calls={actual_calls}")
        if cid == 0x1e7:
            vals = []
            for args, n in obs.items():
                if len(args) != 1:
                    return f"id=0x{cid:03x} bad observed arity={len(args)}"
                vals.extend(args[0] for _ in range(n))
            x = 0
            for v in vals:
                x ^= v
            sig = (len(vals), len(set(vals)), min(vals), max(vals),
                   sum(vals), x)
            if sig != SEGMENT_RESULT_SIG:
                return (f"id=0x{cid:03x} args_sig={sig} "
                        f"want={SEGMENT_RESULT_SIG}")
        elif cid in SEGMENT_ARGS and obs != SEGMENT_ARGS[cid]:
            arg_sum = sum(sum(a) * n for a, n in obs.items())
            want_sum = sum(sum(a) * n for a, n in SEGMENT_ARGS[cid].items())
            return (f"id=0x{cid:03x} args_distinct={len(obs)} "
                    f"arg_sum={arg_sum} want_sum={want_sum}")
    return None


def validate(entries, combat_entries, counts, argc, statuses, observed=None,
             details=False):
    observed = observed or {}
    tail = {i: n for i, n in counts.items() if i >= TAIL_MIN}
    got = dict(entries=entries, combat_entries=combat_entries, ids=len(counts),
               calls=sum(counts.values()), tail_ids=len(tail),
               tail_calls=sum(tail.values()), statuses=dict(statuses))
    stable = all(len(v) == 1 for v in argc.values())
    drift = segment_drift(counts, argc, observed)
    if got != EXPECTED or not stable or drift:
        if details:
            print_details(counts, argc)
            print_segment(counts, argc, observed)
        if drift:
            raise SystemExit(f"combat regression failed: segment drift {drift}")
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
        observed = collections.defaultdict(collections.Counter)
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
                    args = tuple(int(tok) for tok in parts[2:])
                except Exception:
                    raise Fail("bad log") from None
                if cid > COMBAT_MAX:
                    raise Fail("id out of range")
                if COMBAT_MIN <= cid <= COMBAT_MAX:
                    counts[cid] += 1
                    argc[cid].add(len(args))
                    if cid in SEGMENT_CALLS:
                        observed[cid][args] += 1
        return status, counts, argc, observed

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
    observed = collections.defaultdict(collections.Counter)
    combat_entries = 0
    for status, per_entry, per_argc, per_observed in results:
        statuses[status] += 1
        combat_entries += bool(per_entry)
        counts.update(per_entry)
        for cid, values in per_argc.items():
            argc.setdefault(cid, set()).update(values)
        for cid, values in per_observed.items():
            observed[cid].update(values)
    got = validate(len(entries), combat_entries, counts, argc, statuses,
                   observed, details=args.details)
    print(f"combat: entries={got['entries']} combat_entries={got['combat_entries']} "
          f"ids={got['ids']} calls={got['calls']} "
          f"tail_ids={got['tail_ids']} tail_calls={got['tail_calls']} "
          f"statuses={dict(sorted(statuses.items()))}")
    if args.details:
        print_details(counts, argc)
        print_segment(counts, argc, observed)


if __name__ == "__main__":
    main()
