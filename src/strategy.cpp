#include "junqi/strategy.hpp"
#include <algorithm>
#include <array>
#include <limits>
#include <stdexcept>
#include <vector>

namespace jq {
namespace {

constexpr std::array<double, TYPES> kPieceValue = {
    1000.0, // Commander (a)
    720.0,  // General   (b)
    500.0,  // Division  (c)
    360.0,  // Brigade   (d)
    260.0,  // Regiment  (e)
    190.0,  // Battalion (f)
    130.0,  // Company   (g)
    90.0,   // Platoon   (h)
    240.0,  // Engineer  (i)
    220.0,  // Mine      (j)
    420.0,  // Bomb      (k)
    5000.0  // Flag      (l)
};

double scoreMoveHeuristic(const Observer& obs, Move m) {
    const int ownCell = obs.board.cells[static_cast<std::size_t>(m.from)];
    const int ownType = type(ownCell);
    const int targetCell = obs.board.cells[static_cast<std::size_t>(m.to)];
    double score = 0.0;

    // 1. Immediate flag capture if enemy flag location is publicly revealed.
    if (obs.flagSquare == m.to) {
        return 1e9;
    }

    // 2. Combat expectation against an enemy piece using its public feasible domain.
    if (targetCell < 0) {
        const int eid = obs.enemy[static_cast<std::size_t>(m.to)];
        const uint16_t dom = (eid >= 0 && eid < 25)
            ? obs.belief.domain[static_cast<std::size_t>(eid)]
            : Belief::kAllTypes;
        int feasible = 0;
        double ev = 0.0;
        for (int et = 0; et < TYPES; ++et) {
            if (!(dom & (1u << et))) continue;
            ++feasible;
            const int res = combat(ownType, et);
            if (et == Flag) ev += 5000.0;
            else if (res == 1) ev += kPieceValue[static_cast<std::size_t>(et)];
            else if (res == 2) ev += kPieceValue[static_cast<std::size_t>(et)] - kPieceValue[static_cast<std::size_t>(ownType)];
            else ev -= kPieceValue[static_cast<std::size_t>(ownType)];
        }
        if (feasible > 0) score += ev / double(feasible);
        // Contact resets the quiet-move counter; reward contact when nearing the quiet limit.
        score += 40.0;
    } else {
        // 3. Positional incentives for quiet moves: advance, occupy camps, stay off HQ.
        const int rFrom = row(m.from), rTo = row(m.to);
        score += double(rFrom - rTo) * 14.0;
        if (camp(m.to) && !camp(m.from)) score += 35.0;
        if (!camp(m.to) && camp(m.from)) score -= 18.0;
        if (hq(m.to)) score -= 40.0;
        // Encourage stepping onto railway lines for mobility.
        if (geometry.rail[static_cast<std::size_t>(m.to)] &&
            !geometry.rail[static_cast<std::size_t>(m.from)]) {
            score += 12.0;
        }
    }

    return score;
}

} // namespace

Move chooseRandomMove(const Observer& obs, const RulesConfig&, std::mt19937_64& rng) {
    const auto moves = legalMoves(obs.board, 0);
    if (moves.empty()) throw std::runtime_error("no legal moves available");
    return moves[static_cast<std::size_t>(rng() % moves.size())];
}

Move chooseHeuristicMove(const Observer& obs, const RulesConfig& rules,
                         std::mt19937_64& rng, Budget& budget) {
    const auto moves = legalMoves(obs.board, 0);
    if (moves.empty()) throw std::runtime_error("no legal moves available");

    const int usedQuiet = (rules.quietScope == QuietScope::PerSide)
        ? obs.board.quietBySide[0]
        : obs.board.quiet;
    const int remQuiet = rules.quietLimit - usedQuiet;
    const bool mustContact = (remQuiet <= 1);

    double bestScore = -std::numeric_limits<double>::infinity();
    std::vector<Move> bestMoves;
    for (Move m : moves) {
        if (!budget.consume()) break;
        double s = scoreMoveHeuristic(obs, m);
        if (mustContact && obs.board.cells[static_cast<std::size_t>(m.to)] < 0) {
            s += 2000.0; // Avoid immediate quiet-limit loss.
        }
        if (s > bestScore + 1e-9) {
            bestScore = s;
            bestMoves.assign(1, m);
        } else if (s >= bestScore - 1e-9) {
            bestMoves.push_back(m);
        }
    }
    if (bestMoves.empty()) return chooseRandomMove(obs, rules, rng);
    return bestMoves[static_cast<std::size_t>(rng() % bestMoves.size())];
}

} // namespace jq
