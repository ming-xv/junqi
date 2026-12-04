#pragma once
#include "junqi/budget.hpp"
#include <array>
#include <cstdint>
#include <random>

namespace jq {
// All 25 original tokens stay in this model after capture: unknown dead
// identities still consume inventory. Weights are preferences, not posteriors.
class Belief {
public:
    static constexpr int kTokenCount = 25, kTypeCount = 12;
    static constexpr std::uint16_t kAllTypes = 0x0fff;
    inline static constexpr std::array<int, kTypeCount> initial_counts{
        1,1,2,2,2,2,3,3,3,3,2,1};
    std::array<std::uint16_t, kTokenCount> domain{};
    std::array<std::array<double, kTypeCount>, kTokenCount> weight{};
    Belief();
    // False on contradiction. DeadlineExceeded or false never changes this.
    bool constrain(int id, std::uint16_t mask, Budget* budget = nullptr);
    bool propagate(Budget* budget = nullptr);
    bool feasible(Budget* budget = nullptr) const;
    // Capacity-exact randomized matching; output commits only on success.
    bool sample(std::mt19937_64& rng, std::array<int,kTokenCount>& out,
                Budget* budget = nullptr) const;
    // Capacity-exact autoregressive sampling, the Ataraxos masked-sampling
    // pattern (pyengine/belief/sampling.py) adapted to an exact inventory: draw
    // one token at a time from the residual supply in proportion to weight, so a
    // preference actually reaches the particle. Dead-ends fall back to sample().
    bool sampleConditional(std::mt19937_64& rng, std::array<int,kTokenCount>& out,
                           Budget* budget = nullptr) const;
};
}
