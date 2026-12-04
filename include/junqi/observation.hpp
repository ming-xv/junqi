#pragma once
#include "junqi/belief.hpp"
#include "junqi/rules.hpp"
#include <string>
#include <vector>

namespace jq {
struct ObservationEvent {
    Move move;
    int result;
    bool ownMove;
    std::vector<std::string> flags;
};
class Observer {
public:
    Position board; // Enemy -1 is occupancy only, never its inferred identity.
    std::array<int,60> enemy{}; // Square -> permanent original enemy token id.
    std::array<int,60> ownToken{};
    Belief belief;
    int flagSquare = -1, plies = 0;
    std::array<unsigned,25> enemyMoveCount{};
    std::vector<uint64_t> publicHistory;
    std::string initialLayout;
    std::vector<ObservationEvent> events;
    Observer();
    // The only deployment accepted is our own; no opponent true layout API.
    void reset(const std::string& ownLayout, Budget* budget = nullptr);
    // Flags contain protocol public flag coordinates or "00". Entire update is
    // transactional; caller may retry without a propagation budget if expired.
    void observe(Move move, int result, bool ownMove,
                 const std::vector<std::string>& flags = {}, Budget* budget = nullptr);
    // Simulation-only optimization: identical public evidence, exact inventory
    // feasibility, but defer optional domain GAC pruning until resampling.
    // No sampled hidden identity is accepted as evidence by this interface.
    void observeForSearch(Move move, int result, bool ownMove,
                          const std::vector<std::string>& flags = {}, Budget* budget = nullptr);
    void reveal(const std::vector<std::string>& flags, int deadId = -1,
                Budget* budget = nullptr);
    std::vector<Position> worlds(int count, std::mt19937_64& rng,
                                 Budget* budget = nullptr) const;
    void remember();
private:
    bool commanderKnownAlive_ = true;
    void update(Move move, int result, bool ownMove,
                const std::vector<std::string>& flags, Budget* budget, bool fullPropagation = true);
    void applyReveal(const std::vector<std::string>& flags, int deadId,
                     int deadSquare, Budget* budget);
};
}
