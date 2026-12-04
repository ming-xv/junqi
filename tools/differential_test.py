#!/usr/bin/env python3
"""Compare legal move sets with an independent, standard-library-only oracle.

This runs isolated synthetic positions, never games or the official platform.
The board is transcribed from inspection/image1.jpeg. The oracle deliberately
uses explicit line segments, coordinate tuples and target-to-source path tests;
it does not reuse C++ bitboards, direction tables or generated move code.

Usage: python tools/differential_test.py --referee build/junqi_referee.exe
"""

import argparse
import json
import os
from pathlib import Path
import random
import subprocess
import sys


SQUARES = tuple((r, c) for r in "ABCDEFGHIJKL" for c in range(5))
CAMPS = frozenset((token[0], int(token[1])) for token in
                  "C1 C3 D2 E1 E3 H1 H3 I2 J1 J3".split())
HEADQUARTERS = frozenset((token[0], int(token[1])) for token in
                         "A1 A3 L1 L3".split())
MINE, ENGINEER, FLAG = "j", "i", "l"


def coordinate(point):
    return point[0] + str(point[1])


def line_edges(lines):
    result = set()
    for line in lines:
        points = [(token[0], int(token[1])) for token in line.split()]
        for a, b in zip(points, points[1:]):
            result.add(frozenset((a, b)))
    return result


# Thin lines and thick lines are independent; rail edges are NOT road edges.
# The only links across the centre are F0-G0, F2-G2 and F4-G4.
RAILS = line_edges([
    "B0 B1 B2 B3 B4", "F0 F1 F2 F3 F4", "G0 G1 G2 G3 G4",
    "K0 K1 K2 K3 K4", "B0 C0 D0 E0 F0 G0 H0 I0 J0 K0",
    "B4 C4 D4 E4 F4 G4 H4 I4 J4 K4", "F2 G2",
])
ROADS = line_edges([
    "A0 A1 A2 A3 A4", "C0 C1 C2 C3 C4", "D0 D1 D2 D3 D4",
    "E0 E1 E2 E3 E4", "H0 H1 H2 H3 H4", "I0 I1 I2 I3 I4",
    "J0 J1 J2 J3 J4", "L0 L1 L2 L3 L4",
    "A0 B0", "K0 L0", "A4 B4", "K4 L4",
    "A1 B1 C1 D1 E1 F1", "A2 B2 C2 D2 E2 F2", "A3 B3 C3 D3 E3 F3",
    "G1 H1 I1 J1 K1 L1", "G2 H2 I2 J2 K2 L2", "G3 H3 I3 J3 K3 L3",
    "B0 C1 D2 E3 F4", "B2 C1 D0", "B2 C3 D4", "B4 C3 D2 E1 F0",
    "D0 E1 F2", "D4 E3 F2",
    "G0 H1 I2 J3 K4", "G2 H1 I0", "G2 H3 I4", "G4 H3 I2 J1 K0",
    "I0 J1 K2", "I4 J3 K2",
])
RAIL_NEIGHBOURS = {point: set() for point in SQUARES}
for edge in RAILS:
    a, b = tuple(edge)
    RAIL_NEIGHBOURS[a].add(b)
    RAIL_NEIGHBOURS[b].add(a)


def side_of(unit):
    return 0 if unit.islower() else 1


def engineer_reachable(board, source):
    """Any connected rail path is allowed; occupied stops terminate a path."""
    reached = {source}
    pending = [source]
    while pending:
        here = pending.pop()
        for there in RAIL_NEIGHBOURS[here]:
            if there not in reached:
                reached.add(there)
                if board[there] == ".":
                    pending.append(there)
    return reached - {source}


def straight_path_clear(board, source, target):
    """Test one requested endpoint against its entire straight rail path."""
    sr, sc = ord(source[0]), source[1]
    tr, tc = ord(target[0]), target[1]
    if sr != tr and sc != tc:
        return False
    dr = (tr > sr) - (tr < sr)
    dc = (tc > sc) - (tc < sc)
    previous = source
    r, c = sr + dr, sc + dc
    while True:
        point = chr(r), c
        if frozenset((previous, point)) not in RAILS:
            return False
        if point == target:
            return True
        if board[point] != ".":
            return False
        previous = point
        r, c = r + dr, c + dc


def oracle_moves(encoded, side):
    board = dict(zip(SQUARES, encoded))
    result = set()
    for source in SQUARES:
        unit = board[source]
        if (unit == "." or side_of(unit) != side or unit.lower() in (MINE, FLAG)
                or source in HEADQUARTERS):
            continue
        reachable = engineer_reachable(board, source) if unit.lower() == ENGINEER else None
        for target in SQUARES:
            if source == target:
                continue
            defender = board[target]
            if defender != "." and (side_of(defender) == side or target in CAMPS):
                continue
            if frozenset((source, target)) in ROADS:
                permitted = True
            elif reachable is not None:
                permitted = target in reachable
            else:
                permitted = straight_path_clear(board, source, target)
            if permitted:
                result.add(coordinate(source) + coordinate(target))
    return result


def make_cases(seed, random_count):
    rng = random.Random(seed)
    cases = []
    # Exercise each type on every square, from both orientations, first alone
    # and then among independently drawn friendly and hostile blockers.
    for side in (0, 1):
        for source in range(60):
            for kind in "abcdefghijkl":
                token = kind if side == 0 else kind.upper()
                bare = ["."] * 60
                bare[source] = token
                label = "side={} source={} type={}".format(side, coordinate(SQUARES[source]), kind)
                cases.append(("bare " + label, side, "".join(bare)))
                mixed = bare[:]
                for at in rng.sample([i for i in range(60) if i != source], rng.randint(4, 12)):
                    blocker = rng.choice("abcdefghijkl")
                    mixed[at] = blocker if rng.randrange(2) else blocker.upper()
                cases.append(("blocked " + label, side, "".join(mixed)))
    for i in range(random_count):
        board = ["."] * 60
        for at in rng.sample(range(60), rng.randint(2, 24)):
            token = rng.choice("abcdefghijkl")
            board[at] = token if rng.randrange(2) else token.upper()
        for side in (0, 1):
            cases.append(("sparse={} side={}".format(i, side), side, "".join(board)))
    return cases


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    suffix = ".exe" if os.name == "nt" else ""
    parser.add_argument("--referee", type=Path,
                        default=Path(__file__).resolve().parents[1] / "build" / ("junqi_referee" + suffix))
    parser.add_argument("--seed", type=int, default=20261019)
    parser.add_argument("--random-cases", type=int, default=120)
    parser.add_argument("--timeout", type=float, default=120)
    args = parser.parse_args()
    if args.random_cases < 0 or args.timeout <= 0:
        parser.error("random-cases must be nonnegative and timeout must be positive")
    if not args.referee.is_file():
        parser.error("local referee executable does not exist: {}".format(args.referee))
    if len(ROADS) != 98 or len(RAILS) != 35 or ROADS & RAILS:
        raise AssertionError("independent diagram transcription is inconsistent")
    cases = make_cases(args.seed, args.random_cases)
    expected = [oracle_moves(board, side) for _, side, board in cases]
    commands = "".join("LEGALBOARD {} {}\n".format(side, board) for _, side, board in cases) + "QUIT\n"
    completed = subprocess.run([str(args.referee.resolve())], input=commands, text=True,
                               encoding="utf-8", capture_output=True, timeout=args.timeout, check=False)
    if completed.returncode:
        raise RuntimeError("local referee exited {}: {}".format(completed.returncode, completed.stderr[:500]))
    outputs = completed.stdout.splitlines()
    if len(outputs) != len(cases):
        raise AssertionError("expected {} replies, received {}".format(len(cases), len(outputs)))
    total_moves = 0
    for (label, side, board), want, output in zip(cases, expected, outputs):
        reply = json.loads(output)
        raw = reply.get("moves")
        if not isinstance(raw, list) or any(not isinstance(move, str) for move in raw):
            raise AssertionError("invalid local referee reply for {}: {}".format(label, output))
        got = set(raw)
        if got != want or len(got) != len(raw):
            raise AssertionError("{} synthetic_board={} missing={} extra={} duplicates={}".format(
                label, board, sorted(want - got), sorted(got - want), len(raw) - len(got)))
        total_moves += len(want)
    print("PASS independent legal-move oracle: positions={} moves={} seed={} roads=98 rails=35; no games run".format(
        len(cases), total_moves, args.seed))
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (AssertionError, RuntimeError, OSError, subprocess.TimeoutExpired, ValueError) as exc:
        print("FAIL independent legal-move oracle: {}".format(exc), file=sys.stderr)
        sys.exit(1)
