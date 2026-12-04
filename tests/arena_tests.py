"""Fault-injected driver contracts. No real games or player processes here."""
import importlib.util
import json
from pathlib import Path
from types import SimpleNamespace
import tempfile
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location("arena_under_test", ROOT / "tools/arena.py")
arena = importlib.util.module_from_spec(spec)
spec.loader.exec_module(arena)
LAYOUT = "bicgcakdgifgeekdfhjhihjlj"
SECRET = "UNTRUSTED_PRIVATE_IDENTITY_CANARY"


def settings(**changes):
    values = dict(player="candidate.exe", opponent_player="opponent.exe", referee="referee.exe",
                  config=None, opponent_config=None, opponent="pimc", mode="pimc", seed=400,
                  quiet_policy="mover", quiet_count="shared", time_ms=250, nodes=4000000,
                  work=500000000, samples=32, depth=6, deterministic=False, library=None,
                  max_plies=200, response_timeout=5, games=2, jobs=1)
    values.update(changes)
    return SimpleNamespace(**values)


def fake_factory(fault=None, fault_side=0):
    launched = []

    class Fake:
        def __init__(self, command):
            self.command = list(map(str, command))
            self.ref = self.command[0] == "referee.exe"
            self.side = sum(not p.ref for p in launched) if not self.ref else None
            self.errors = []
            self.sent = []
            self.moves = 0
            self.pending = None
            launched.append(self)

        def request(self, line, timeout=5):
            self.sent.append(line)
            if self.ref:
                if fault == "referee" and line.startswith("INIT"):
                    raise RuntimeError(SECRET)
                if line.startswith("INIT"):
                    bad = fault == "invalid_layout" and line.split()[1] == "a" * 25
                    return json.dumps({"error": SECRET} if bad else self.state())
                if line.startswith("MOVE"):
                    self.moves += 1
                    state = self.state()
                    state.update(accepted=fault != "illegal", result=3)
                    if fault == "illegal":
                        state.update(winner=1-int(line.split()[1]), reason=1)
                    elif fault == "cumulative_timeout":
                        state.update(winner=1-int(line.split()[1]), reason=4)
                    elif self.moves >= 2:
                        state.update(winner=-1 if fault == "draw" else 0, reason=2 if fault == "draw" else 3)
                    return json.dumps(state)
                raise AssertionError("Unexpected referee command: " + line.split()[0])
            if line.startswith("INFO"):
                return "NAME fake"
            if line.startswith("START"):
                return "ARRAY " + ("a" * 25 if fault == "invalid_layout" and self.side == fault_side else LAYOUT)
            if line.startswith("GO"):
                if self.side == fault_side:
                    if fault == "crash":
                        raise RuntimeError(SECRET)
                    if fault == "interrupt":
                        raise KeyboardInterrupt()
                    if fault == "watchdog":
                        raise TimeoutError(SECRET)
                    if fault == "framing":
                        return SECRET
                    if fault == "coordinate":
                        return "BESTMOVE Z9Z9"
                return "BESTMOVE G1H1"
            raise AssertionError("Unexpected player request: " + line.split()[0])

        def state(self):
            return dict(turn=self.moves % 2, winner=-2, reason=0, quiet=self.moves,
                        quiet_by_side=[(self.moves+1)//2, self.moves//2], quiet_scope="shared",
                        elapsed=[1, 1], flags=[-1, -1])

        def send(self, line):
            self.sent.append(line)
            if line.startswith("END") and fault == "end_send":
                raise BrokenPipeError(SECRET)

        def close(self):
            pass

    return Fake, launched


class ArenaContracts(unittest.TestCase):
    def run_case(self, fault=None, side=0, game=0, **kw):
        fake, launched = fake_factory(fault, side)
        with patch.object(arena, "Process", fake):
            result = arena.play(settings(**kw), game)
        self.assertNotIn(SECRET, json.dumps(result))
        # Protocol only: neither player receives either deployment string.
        for player in [p for p in launched if not p.ref]:
            self.assertTrue(all(LAYOUT not in message and "a" * 25 not in message for message in player.sent))
        return result, launched

    def test_crash_is_loss_in_both_seats(self):
        for game in (0, 1):
            r, _ = self.run_case("crash", side=game, game=game)
            self.assertEqual(r["winner"], 1-game)
            self.assertEqual(r["candidate_score"], 0)
            self.assertEqual(r["fault_owner"], "candidate")
            self.assertEqual(r["fault_type"], "crash")
            summary = arena.summarize([r], planned_games=2)
            self.assertEqual(summary["losses"], 1)

    def test_opponent_crash_is_candidate_win(self):
        r, _ = self.run_case("crash", side=1)
        self.assertEqual((r["winner"], r["candidate_score"], r["fault_owner"]), (0, 1, "opponent"))

    def test_bad_move_framing_and_coordinate_are_player_losses(self):
        for fault in ("framing", "coordinate"):
            r, _ = self.run_case(fault)
            self.assertEqual((r["candidate_score"], r["fault_owner"]), (0, "candidate"))
            self.assertEqual(r["fault_type"], "protocol")

    def test_watchdog_is_separate_failure(self):
        r, _ = self.run_case("watchdog")
        self.assertEqual(r["candidate_score"], 0)
        self.assertEqual(r["fault_type"], "watchdog_timeout")

    def test_referee_error_is_not_draw_or_player_loss(self):
        r, _ = self.run_case("referee")
        self.assertIsNone(r["winner"])
        self.assertIsNone(r["candidate_score"])
        self.assertEqual(r["fault_owner"], "external")

    def test_invalid_layout_is_owned_by_its_player(self):
        r, _ = self.run_case("invalid_layout")
        self.assertEqual((r["winner"], r["candidate_score"], r["fault_owner"]), (1, 0, "candidate"))

    def test_illegal_move_is_loss(self):
        r, _ = self.run_case("illegal")
        self.assertEqual((r["candidate_score"], r["fault_type"]), (0, "illegal"))

    def test_cumulative_timeout_distinct_from_watchdog(self):
        r, _ = self.run_case("cumulative_timeout")
        self.assertEqual((r["candidate_score"], r["fault_type"]), (0, "cumulative_timeout"))

    def test_end_delivery_does_not_overwrite_adjudication(self):
        r, _ = self.run_case("end_send")
        self.assertEqual((r["winner"], r["candidate_score"]), (0, 1))

    def test_cap_remains_unfinished(self):
        r, _ = self.run_case(max_plies=1)
        self.assertIsNone(r["winner"])
        self.assertIsNone(r["candidate_score"])
        self.assertEqual(r["status"], "unfinished")

    def test_roles_seeds_and_layout_hashes_follow_identity(self):
        a, pa = self.run_case(game=0)
        b, pb = self.run_case(game=1)
        self.assertEqual(a["pair_id"], b["pair_id"])
        self.assertEqual((a["leg"], b["leg"]), (0, 1))
        self.assertEqual(a["role_seeds"], b["role_seeds"])
        self.assertEqual(a["role_seeds"], {"candidate": 400, "opponent": 401})
        self.assertEqual(pa[0].command[0], "candidate.exe")
        self.assertEqual(pb[0].command[0], "opponent.exe")
        self.assertNotIn(LAYOUT, json.dumps(a))
        summary = arena.summarize([a, b], planned_games=2)
        self.assertEqual((summary["wins"], summary["losses"], summary["draws"]), (1, 1, 0))

    def test_confirmed_draw_is_half_point(self):
        a, _ = self.run_case("draw", game=0)
        b, _ = self.run_case("draw", game=1)
        s = arena.summarize([a, b], planned_games=2)
        self.assertEqual((s["draws"], s["score_rate"], s["paired"]["complete_pairs"]), (2, .5, 1))
        self.assertIsNone(s["paired"]["paired_bootstrap_95"])

    def test_broken_pair_not_used_for_paired_interval(self):
        a, _ = self.run_case(game=0)
        b, _ = self.run_case(game=1)
        b["role_seeds"]["candidate"] += 1
        s = arena.summarize([a, b], planned_games=2)
        self.assertEqual(s["completed"], 2)
        self.assertEqual(s["paired"]["complete_pairs"], 0)
        self.assertEqual(len(s["paired"]["excluded_pairs"]), 1)

    def test_checkpoint_preserves_crash_and_unfinished(self):
        a, _ = self.run_case("crash")
        b, _ = self.run_case(game=1, max_plies=1)
        with tempfile.TemporaryDirectory() as tmp:
            p = Path(tmp)/"report.json"
            arena.write_report(p, settings(), {}, [a], "running")
            arena.write_report(p, settings(), {}, [a, b], "completed")
            data = json.loads(p.read_text(encoding="utf-8"))
        self.assertEqual((data["summary"]["losses"], data["summary"]["unfinished"]), (1, 1))
        self.assertEqual(len(data["games"]), 2)

    def test_interruption_carries_started_game(self):
        fake, _ = fake_factory("interrupt")
        with patch.object(arena, "Process", fake), self.assertRaises(arena.InterruptedGame) as caught:
            arena.play(settings(), 0)
        self.assertEqual(caught.exception.result["status"], "unfinished")
        self.assertIsNone(caught.exception.result["candidate_score"])


if __name__ == "__main__":
    unittest.main(verbosity=2)
