#pragma once
#include "junqi/budget.hpp"
#include "junqi/observation.hpp"
#include "junqi/rules.hpp"
#include <random>

namespace jq {

// Uniformly random legal move (always safe as a fallback or sanity-check baseline).
Move chooseRandomMove(const Observer& obs, const RulesConfig& rules, std::mt19937_64& rng);

// Lightweight 1-ply public-information heuristic baseline.
// Replace or extend this function with your own search / belief / NNUE engine!
Move chooseHeuristicMove(const Observer& obs, const RulesConfig& rules,
                         std::mt19937_64& rng, Budget& budget);

} // namespace jq
