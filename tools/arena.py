"""Isolated protocol tournament. Only the referee process receives both arrays.

Player stdin contains official protocol messages only. Public replay JSON omits
arrays, sampled identities and referee truth. END 2 is used solely as a local
transport close for draws/capped games, whose truth is recorded separately.
"""
import argparse
import collections
import hashlib
import json
import math
import os
import platform
from pathlib import Path
import queue
import random
import subprocess
import threading
import time


class Process:
    def __init__(self, command):
        flags = subprocess.CREATE_NO_WINDOW if os.name == "nt" else 0
        self.p = subprocess.Popen([str(x) for x in command], stdin=subprocess.PIPE,
                                  stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                                  text=True, encoding="utf-8", errors="replace", bufsize=1,
                                  creationflags=flags)
        self.output = queue.Queue()
        self.errors = []

        def read_output():
            for line in self.p.stdout:
                self.output.put(line.rstrip("\r\n"))
            self.output.put(None)

        def read_errors():
            for line in self.p.stderr:
                # Only player public performance/error messages; never referee truth.
                if len(self.errors) < 1000:
                    self.errors.append(line.rstrip())

        threading.Thread(target=read_output, daemon=True).start()
        threading.Thread(target=read_errors, daemon=True).start()

    def send(self, line):
        self.p.stdin.write(line + "\n")
        self.p.stdin.flush()

    def receive(self, timeout=5):
        try:
            result = self.output.get(timeout=timeout)
        except queue.Empty as e:
            raise TimeoutError("player/referee response timeout") from e
        if result is None:
            raise RuntimeError("process exited: " + " | ".join(self.errors[-3:]))
        return result

    def request(self, line, timeout=5):
        self.send(line)
        return self.receive(timeout)

    def close(self):
        if self.p.poll() is None:
            try:
                self.p.stdin.close()
                self.p.wait(timeout=2)
            except (OSError, subprocess.TimeoutExpired):
                self.p.kill()
                self.p.wait(timeout=2)


def square(s):
    if len(s) != 2 or not "A" <= s[0] <= "L" or s[1] not in "01234":
        raise ValueError("invalid move coordinate")
    return (ord(s[0]) - 65) * 5 + int(s[1])


def coord(s):
    return chr(65 + s // 5) + str(s % 5)


def transform(move, side):
    a, b = square(move[:2]), square(move[2:])
    return coord(59 - a if side else a) + coord(59 - b if side else b)


def flag_for(flags, recipient):
    location = flags[1 - recipient]
    return "00" if location < 0 else coord(59 - location if recipient else location)


class PlayerFailure(Exception):
    def __init__(self, side, kind):
        self.side, self.kind = side, kind


class InterruptedGame(KeyboardInterrupt):
    def __init__(self, result):
        self.result = result


def digest(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


def build_command(args, role, role_seed):
    candidate = role == "candidate"
    executable = args.player if candidate else (getattr(args, "opponent_player", None) or args.player)
    config = getattr(args, "config" if candidate else "opponent_config", None)
    command = [str(executable)]
    if config:
        command += ["--config", str(config)]
    command += ["--mode", args.mode if candidate else args.opponent, "--seed", str(role_seed),
                "--quiet-policy", args.quiet_policy, "--quiet-count", args.quiet_count,
                "--time-ms", str(args.time_ms), "--nodes", str(args.nodes),
                "--work", str(args.work), "--samples", str(args.samples), "--depth", str(args.depth)]
    if args.deterministic:
        command.append("--deterministic")
    if args.library:
        command += ["--layout-library", str(args.library)]
    return command


def play(args, game):
    processes, players = [], []
    search_side = game % 2
    role = lambda side: "candidate" if side == search_side else "opponent"
    seeds = {"candidate": args.seed + (game // 2) * 2, "opponent": args.seed + (game // 2) * 2 + 1}
    commands = {r: build_command(args, r, seeds[r]) for r in seeds}
    result = {"game": game, "pair_id": game // 2, "leg": game % 2, "role_seeds": seeds,
              "search_side": search_side, "commands": commands, "layout_sha256": {},
              "modes": [args.mode if s == search_side else args.opponent for s in range(2)],
              "quiet_policy": args.quiet_policy, "quiet_scope": args.quiet_count,
              "winner": None, "candidate_score": None, "status": "unfinished",
              "fault_owner": "none", "fault_type": "none", "plies": 0,
              "reason": None, "illegal": 0, "timeout": 0, "error": None,
              "durations_ms": [], "elapsed_ms_by_side": [0, 0], "events": [], "close_failures": 0}

    def fail(side, kind):
        result.update(winner=1-side, candidate_score=int(side != search_side), status="valid",
                      fault_owner=role(side), fault_type=kind, reason=kind, error="player_"+kind)
        result["illegal"] = int(kind == "illegal")
        result["timeout"] = int(kind in ("watchdog_timeout", "cumulative_timeout"))

    def request_player(side, message):
        try:
            return players[side].request(message, args.response_timeout)
        except TimeoutError:
            raise PlayerFailure(side, "watchdog_timeout") from None
        except (RuntimeError, OSError):
            raise PlayerFailure(side, "crash") from None

    def ref_request(message, layout_check=False):
        state = json.loads(referee.request(message, args.response_timeout))
        if "error" in state:
            if layout_check:
                return None
            raise RuntimeError("referee_error")
        if state.get("winner") not in (-2, -1, 0, 1) or state.get("turn") not in (0, 1):
            raise RuntimeError("invalid_referee_state")
        return state

    try:
        for side in range(2):
            player = Process(commands[role(side)])
            players.append(player); processes.append(player)
        referee = Process([args.referee]); processes.append(referee)
        arrays = []
        for side in range(2):
            if not request_player(side, "INFO 1.0").startswith("NAME "):
                raise PlayerFailure(side, "protocol")
            array = request_player(side, f"START {side} 1800 31")
            if not array.startswith("ARRAY ") or len(array) != 31 or any(c not in "abcdefghijkl" for c in array[6:]):
                raise PlayerFailure(side, "protocol")
            layout = array[6:]
            result["layout_sha256"][role(side)] = hashlib.sha256(layout.encode("ascii")).hexdigest()
            # Validate each returned layout with the existing isolated referee.
            # No new validator or platform API; overwrite this setup before play.
            if ref_request(f"INIT {layout} {layout} 0 1800000 31 {args.quiet_policy} {args.quiet_count}", True) is None:
                raise PlayerFailure(side, "layout")
            arrays.append(layout)
        state = ref_request(f"INIT {arrays[0]} {arrays[1]} 0 1800000 31 {args.quiet_policy} {args.quiet_count}")
        next_go = "GO 0000 0 00"
        for ply in range(args.max_plies):
            side = state["turn"]
            began = time.perf_counter()
            response = request_player(side, next_go)
            elapsed = (time.perf_counter() - began) * 1000
            result["durations_ms"].append(round(elapsed, 3))
            if not response.startswith("BESTMOVE ") or len(response) != 13:
                raise PlayerFailure(side, "protocol")
            try:
                global_move = transform(response[9:], side)
            except ValueError:
                raise PlayerFailure(side, "protocol") from None
            state = ref_request(f"MOVE {side} {global_move} {math.ceil(elapsed)}")
            result["elapsed_ms_by_side"] = state["elapsed"]
            if not state["accepted"]:
                if state["winner"] != 1-side or state["reason"] != 1:
                    raise RuntimeError("invalid_illegal_adjudication")
                fail(side, "illegal")
                break
            result["events"].append({"side": side, "move": global_move, "result": state["result"],
                                     "flags": state["flags"], "quiet": state["quiet"],
                                     "quiet_by_side": state["quiet_by_side"], "quiet_scope": state["quiet_scope"]})
            result["plies"] = ply + 1
            if state["winner"] != -2:
                winner = state["winner"]
                result.update(winner=winner, reason=state["reason"], status="valid",
                              candidate_score=0.5 if winner == -1 else int(winner == search_side))
                if state["reason"] == 4:
                    fail(1-winner, "cumulative_timeout")
                # A closed player's RESULT/END pipe cannot undo adjudication.
                try:
                    players[side].send(f"RESULT {state['result']} {flag_for(state['flags'], side)}")
                except (RuntimeError, OSError):
                    result["close_failures"] += 1
                break
            try:
                players[side].send(f"RESULT {state['result']} {flag_for(state['flags'], side)}")
            except (RuntimeError, OSError):
                raise PlayerFailure(side, "crash") from None
            next_side = 1-side
            next_go = f"GO {transform(global_move, next_side)} {state['result']} {flag_for(state['flags'], next_side)}"
        if result["winner"] is None:
            result["reason"] = "test_cap_unfinished"
    except PlayerFailure as error:
        fail(error.side, error.kind)
    except KeyboardInterrupt:
        result["reason"] = "interrupted_unfinished"
        raise InterruptedGame(result) from None
    except Exception:
        # Never copy untrusted stdout/stderr (possibly hidden data) into reports.
        result.update(status="external_invalid", fault_owner="external", fault_type="harness_or_referee",
                      reason="harness_or_referee_failure", error="harness_or_referee_failure")
    finally:
        for side, player in enumerate(players):
            winner = result["winner"]
            code = 2 if winner is None or winner == -1 else int(winner == side)
            try:
                player.send(f"END {code}")
            except (RuntimeError, OSError):
                result["close_failures"] += 1
        for process in processes:
            try:
                process.close()
            except (RuntimeError, OSError, subprocess.TimeoutExpired):
                result["close_failures"] += 1
    return result


def paired_score_interval(results, bootstrap_samples=20000, seed=20261023):
    groups = collections.defaultdict(list)
    for result in results:
        groups[result["pair_id"]].append(result)
    scores, excluded = [], []
    for pair, rows in sorted(groups.items()):
        if len(rows) != 2 or {r["leg"] for r in rows} != {0, 1}:
            excluded.append({"pair_id": pair, "reason": "incomplete_pair"}); continue
        if any(r["status"] != "valid" or r["candidate_score"] is None for r in rows):
            excluded.append({"pair_id": pair, "reason": "unadjudicated_leg"}); continue
        if rows[0]["role_seeds"] != rows[1]["role_seeds"] or rows[0]["layout_sha256"] != rows[1]["layout_sha256"]:
            excluded.append({"pair_id": pair, "reason": "unmatched_seed_or_layout"}); continue
        scores.append(sum(r["candidate_score"] for r in rows)/2)
    interval = None
    if len(scores) >= 2 and bootstrap_samples > 0:
        rng = random.Random(seed)
        means = sorted(sum(rng.choice(scores) for _ in scores)/len(scores) for _ in range(bootstrap_samples))
        interval = [means[int(.025*(len(means)-1))], means[int(.975*(len(means)-1))]]
    return {"complete_pairs": len(scores), "pair_scores": scores,
            "score_rate": sum(scores)/len(scores) if scores else None,
            "paired_bootstrap_95": interval, "bootstrap_seed": seed,
            "excluded_pairs": excluded, "acceptance_evidence": False,
            "limitation": "Development description only; few pairs/duplicate layouts can give misleadingly narrow intervals. No strength acceptance."}


def summarize(results, planned_games=None, bootstrap_samples=20000):
    complete = [r for r in results if r["status"] == "valid" and r["candidate_score"] is not None]
    wins = sum(r["candidate_score"] == 1 for r in complete)
    draws = sum(r["candidate_score"] == .5 for r in complete)
    times = sorted(t for r in results for t in r["durations_ms"])
    percentile = lambda p: times[min(len(times)-1, int(p*(len(times)-1)))] if times else None
    faults = {role: dict(collections.Counter(r["fault_type"] for r in results if r["fault_owner"] == role))
              for role in ("candidate", "opponent", "external")}
    return {"planned_games": planned_games, "games": len(results), "completed": len(complete),
            "wins": wins, "draws": draws, "losses": len(complete)-wins-draws,
            "score_rate": (wins+.5*draws)/len(complete) if complete else None,
            "illegal": sum(r["illegal"] for r in results), "timeouts": sum(r["timeout"] for r in results),
            "errors": sum(bool(r["error"]) for r in results), "faults_by_role": faults,
            "unfinished": sum(r["status"] == "unfinished" for r in results),
            "external_invalid": sum(r["status"] == "external_invalid" for r in results),
            "p95_ms": percentile(.95), "p99_ms": percentile(.99), "max_ms": max(times) if times else None,
            "paired": paired_score_interval(results, bootstrap_samples)}


def fingerprint(args):
    def arm(executable, config):
        path = Path(executable).resolve()
        ini = Path(config).resolve() if config else path.with_name("player.ini")
        return {"executable": str(path), "exe_sha256": digest(path), "configuration": str(ini),
                "config_sha256": digest(ini) if ini.is_file() else None,
                "config_text": ini.read_text(encoding="utf-8-sig") if ini.is_file() else None}
    return {"candidate": arm(args.player, args.config),
            "opponent": arm(args.opponent_player or args.player, args.opponent_config),
            "referee": {"path": str(Path(args.referee).resolve()), "sha256": digest(args.referee)},
            "driver_sha256": digest(__file__),
            "library_sha256": digest(args.library) if args.library else None,
            "machine": {"os": platform.platform(), "cpu": os.environ.get("PROCESSOR_IDENTIFIER", platform.processor()),
                        "logical_cpus": os.cpu_count(), "match_jobs": args.jobs},
            "scope": "development; fixed total 1800 seconds per player; CLI budgets override config; no acceptance claim"}


def write_report(path, args, manifest, results, status):
    path = Path(path); path.parent.mkdir(parents=True, exist_ok=True)
    report = {"status": status, "settings": vars(args), "manifest": manifest,
              "summary": summarize(results, args.games), "games": sorted(results, key=lambda r: r["game"])}
    temporary = path.with_suffix(path.suffix+".tmp")
    temporary.write_text(json.dumps(report, ensure_ascii=False, indent=2), encoding="utf-8")
    temporary.replace(path)


def main():
    root = Path(__file__).resolve().parents[1]
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--player", default=str(root / "build/junqi_player.exe"))
    parser.add_argument("--opponent-player", help="independent frozen executable; defaults to --player")
    parser.add_argument("--config", help="candidate configuration, followed by shared CLI overrides")
    parser.add_argument("--opponent-config", help="opponent configuration, followed by shared CLI overrides")
    parser.add_argument("--referee", default=str(root / "build/junqi_referee.exe"))
    parser.add_argument("--mode", default="belief", choices=["belief", "ismcts", "pimc", "heuristic", "random"])
    parser.add_argument("--opponent", default="pimc", choices=["belief", "ismcts", "pimc", "heuristic", "random"])
    parser.add_argument("--games", type=int, default=8)
    parser.add_argument("--jobs", type=int, default=1)
    parser.add_argument("--seed", type=int, default=100)
    parser.add_argument("--quiet-policy", choices=["mover", "next"], required=True)
    parser.add_argument("--quiet-count", choices=["shared", "per-side"], default="shared")
    parser.add_argument("--time-ms", type=int, default=100)
    parser.add_argument("--nodes", type=int, default=500)
    parser.add_argument("--work", type=int, default=100000)
    parser.add_argument("--samples", type=int, default=8)
    parser.add_argument("--depth", type=int, default=3)
    parser.add_argument("--max-plies", type=int, default=1000)
    parser.add_argument("--response-timeout", type=float, default=5.0)
    parser.add_argument("--deterministic", action="store_true")
    parser.add_argument("--library")
    parser.add_argument("--output", default=str(root / "results/arena.json"))
    args = parser.parse_args()
    if args.jobs != 1 or args.games < 2 or args.games % 2:
        parser.error("paired development requires jobs=1 and a positive even number of games")
    if args.response_timeout <= args.time_ms / 1000:
        parser.error("external response watchdog must exceed the selected move time")
    if args.max_plies < 1 or args.samples < 1 or args.depth < 1 or args.time_ms < 1 or args.nodes < 0 or args.work < 0:
        parser.error("invalid budget or ply cap")
    out = Path(args.output)
    if out.exists():
        parser.error("output already exists; choose a new batch filename")
    for name in ("player", "opponent_player", "referee", "config", "opponent_config", "library"):
        if getattr(args, name):
            setattr(args, name, str(Path(getattr(args, name)).resolve()))
    manifest = fingerprint(args)
    results = []
    write_report(out, args, manifest, results, "running")
    try:
        for game in range(args.games):
            r = play(args, game); results.append(r)
            write_report(out, args, manifest, results, "running")
            print(json.dumps({k: r[k] for k in ("game", "winner", "plies", "reason", "error")}), flush=True)
    except InterruptedGame as stopped:
        results.append(stopped.result)
        write_report(out, args, manifest, results, "interrupted")
        return 130
    except KeyboardInterrupt:
        write_report(out, args, manifest, results, "interrupted")
        return 130
    if fingerprint(args) != manifest:
        write_report(out, args, manifest, results, "invalid_files_changed")
        return 2
    write_report(out, args, manifest, results, "completed")
    summary = summarize(results, args.games)
    print(json.dumps(summary), flush=True)
    return int(summary["illegal"] > 0 or summary["timeouts"] > 0 or summary["errors"] > 0 or summary["unfinished"] > 0)


if __name__ == "__main__":
    raise SystemExit(main())
