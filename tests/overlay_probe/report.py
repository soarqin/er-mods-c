"""Read a probe-*.bin file, live or after an offline game session."""
import argparse
import collections
import json
from pathlib import Path
import struct

RECORD = struct.Struct("<IIQ16s4Q")
FATAL = {"wrong_build", "scan_error", "init_error", "hook_error", "enable_error"}
LIFETIME = {"view_free", "menu_free", "flags_free", "data_free", "repo_free", "file_finish", "file_close", "heap_finish"}


def records(path):
    with path.open("rb") as f:
        while raw := f.read(RECORD.size):
            commit, thread, tick, label, *values = RECORD.unpack(raw)
            if not commit:
                break
            yield label.rstrip(b"\0").decode("ascii"), thread, tick, *values


def stats(values):
    v = sorted(values)
    if not v:
        return {"n": 0}
    return {"n": len(v), **{name: round(v[round((len(v) - 1) * q)], 3)
                            for name, q in (("p50", .5), ("p95", .95), ("p99", .99), ("max", 1))}}


def analyze(path):
    events, errors, roots, calls = (collections.Counter() for _ in range(4))
    timings, threads = collections.defaultdict(list), collections.defaultdict(set)
    requests, transitions, lifetime, marks = {}, [], [], []
    successful, published = {}, {}
    active, joins, teardown = {}, collections.Counter(), collections.Counter()
    previous_roots = previous_state = previous_managers = None
    previous_enter = previous_valid = started = None
    closing = False
    batch = total = 0
    elapsed = 0.0
    for kind, thread, tick, a, b, c, d in records(path):
        total += 1
        if started is None:
            if kind != "clock" or b != 1:
                raise ValueError("Not an overlay probe v1 trace")
            started, frequency = tick, a
        events[kind] += 1
        threads[kind].add(thread)
        seconds = round((tick - started) / frequency, 3)
        if kind in FATAL or kind in {"parallel", "overlap", "blocked", "rejected"}:
            errors[kind] += 1
        if kind == "enter":
            active[a] = (thread, c)
            calls[hex(b)] += 1
            if previous_enter and c == 1:
                timings["interval_ms"].append((tick - previous_enter) * 1000 / frequency)
                if tick - previous_enter > frequency // 20:
                    events["gaps_over_50ms"] += 1
            if c == 1:
                previous_enter = tick
            else:
                events["nested"] += 1
        elif kind == "join":
            joins[a] += 1
            if b != 4 or c != 2**64 - 1:
                errors["unfinished_join"] += 1
            if active.get(a) != (thread, d):
                errors["join_context"] += 1
        elif kind == "exit":
            owner, depth = active.pop(a, (None, None))
            if owner != thread or b != joins.pop(a, 0):
                errors["dispatch_context"] += 1
            if depth == 1 and not d:
                if b == c == 1:
                    successful[a] = thread
                else:
                    errors["dispatch_count"] += 1
        elif kind == "roots":
            if previous_roots:
                for name, x, y in zip(("menu", "view", "player"), previous_roots, (b, c, d)):
                    if x != y:
                        roots[name] += 1
            previous_roots = (b, c, d)
        elif kind == "managers":
            if previous_managers:
                for name, x, y in zip(("flags", "repository", "files"), previous_managers, (b, c, d)):
                    if x != y:
                        roots[name] += 1
            previous_managers = (b, c, d)
        elif kind == "sample":
            if successful.pop(a, None) != thread:
                errors["unexpected_sample"] += 1
            published[a] = (tick, bool(c))
            events["valid" if c else "invalid"] += 1
            if previous_state != (c, d):
                transitions.append([seconds, a, bool(c), d])
                previous_state = c, d
                previous_valid = None
            if c and previous_valid is not None:
                ms = (tick - previous_valid) * 1000 / frequency
                timings["gameplay_interval_ms"].append(ms)
                events["fast" if ms < 12.5 else "normal" if ms < 25 else "slow"] += 1
            previous_valid = tick if c else None
            elapsed = b * 1e6 / frequency
            timings["valid_us" if c else "invalid_us"].append(elapsed)
        elif kind == "map":
            if d >> 32:
                errors["row_read"] += d >> 32
            if previous_state and previous_state[0]:
                if c:
                    events["markers"] += 1
                timings["collect_us" if d else "steady_us"].append(elapsed)
                events["map_%08x" % b] += 1
                if b == 0xffffffff:
                    events["uninitialized_map"] += 1
        elif kind == "scene":
            item = published.pop(a, None)
            if item and item[1]:
                timings["to_scene_ms"].append((tick - item[0]) * 1000 / frequency)
        elif kind == "menu" and c:
            errors["menu_during_sample"] += 1
        elif kind in {"mark", "stop"}:
            marks.append([seconds, kind, a, b])
        elif kind in LIFETIME:
            lifetime.append([seconds, kind, "enter" if a else "leave", thread, c])
            teardown[kind, thread] += 1 if a else -1
            if teardown[kind, thread] < 0:
                errors["unpaired_teardown"] += 1
            if b:
                errors["teardown_during_sample"] += 1
            if kind in ("file_finish", "file_close", "heap_finish"):
                closing = True
        elif kind == "request":
            if not a:
                errors["request_failed"] += 1
            elif a in requests:
                errors["duplicate_request"] += 1
            else:
                requests[a] = {}
        elif kind in {"complete", "dispose", "release", "submit", "poll", "rejected"}:
            if kind == "submit" and closing:
                errors["late_submit"] += 1
            if a not in requests:
                errors["unknown_request"] += 1
                continue
            req = requests[a]
            if kind in req:
                errors["duplicate_" + kind] += 1
            req[kind] = tick
            if kind == "submit":
                req["allocator"] = c
            elif kind == "complete":
                if b != 1 or not c or d != req.get("allocator"):
                    errors["completion"] += 1
                if "release" in req:
                    events["completed_after_release"] += 1
                if "submit" in req:
                    timings["submit_to_complete_ms"].append((tick - req["submit"]) * 1000 / frequency)
            elif kind == "poll" and (b != 1 or not c):
                errors["poll_failed"] += 1
            if {"submit", "release", "complete", "dispose"} <= req.keys():
                del requests[a]
        elif kind == "io_ticks":
            if c != batch:
                timings["io_batch_us"].append(b * 1e6 / frequency)
                batch = c
        elif kind == "orphan":
            if events["enter"]:
                errors["unpaired_join"] += 1
            else:
                events["during_install"] += 1
    if started is None or not events["ready"]:
        errors["not_ready"] += 1
    if len(threads["sample"]) > 1 or not threads["submit"] <= threads["sample"]:
        errors["unexpected_thread"] += 1
    if events["during_install"] > 1:
        errors["startup_joins"] += 1
    if path.stat().st_size == RECORD.size * total:
        errors["trace_full"] += 1
    return dict(events=dict(events), errors=dict(errors), entry_callers=dict(calls),
                threads={k: sorted(v) for k, v in threads.items() if k in (
                    "enter", "join", "sample", "scene", "menu", "submit", "complete", "dispose")},
                outstanding=dict(io=len(requests), samples=len(successful), frames=len(active),
                                 teardown=sum(map(abs, teardown.values()))),
                timings={k: stats(v) for k, v in timings.items()}, root_changes=dict(roots),
                transitions=transitions, lifecycle=lifetime, marks=marks)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("trace", type=Path)
    parser.add_argument("--final", action="store_true", help="fail on incomplete trace or untested shutdown")
    opts = parser.parse_args()
    result = analyze(opts.trace)
    print(json.dumps(result, indent=2))
    if opts.final:
        required = {"valid", "invalid", "file_close", "file_finish", "scene", "submit", "completed_after_release",
                    "markers", "menu", "view_free", "heap_finish"}
        if result["errors"] or any(result["outstanding"].values()) or not required <= result["events"].keys():
            raise SystemExit(1)
