#pragma once
#include "junqi/rules.hpp"

namespace jq {
enum class EndReason { Ongoing, IllegalMove, NoMoves, FlagLost, Timeout, QuietLimit };
// Only public facts; never contains the identity of an unrevealed enemy piece.
struct AttackResult {
    int side = -1;
    Move move{};
    int result = -1;
    std::array<int, 2> flagSquares{{-1, -1}};
};
struct RefereeResult {
    bool accepted = false;
    AttackResult event{};
    int winner = -2;
    EndReason reason = EndReason::Ongoing;
};
// Owns truth for simulation only. A player must be given a separate public view.
class Referee {
public:
    explicit Referee(Position initial, RulesConfig config = {});
    Referee(const std::string& bottomLayout, const std::string& topLayout,
            int first = 0, RulesConfig config = {});
    RefereeResult submit(Move move, std::int64_t elapsedMs = 0);
    // For deadline/no-response simulations. Records which clock crossed first.
    void chargeTime(int side, std::int64_t elapsedMs);
    const Position& position() const { return position_; }
    const std::array<std::int64_t, 2>& elapsed() const { return elapsed_; }
    const std::array<int, 2>& revealedFlags() const { return flags_; }
    int result() const { return winner_; }
    EndReason reason() const { return reason_; }
    bool finished() const { return winner_ != -2; }
private:
    void recordTime(int side, std::int64_t elapsedMs);
    void revealFlags();
    void adjudicate();
    Position position_;
    RulesConfig config_;
    std::array<std::int64_t, 2> elapsed_{{0, 0}};
    std::array<int, 2> flags_{{-1, -1}};
    int firstTimeout_ = -1, winner_ = -2;
    EndReason reason_ = EndReason::Ongoing;
};
} // namespace jq
