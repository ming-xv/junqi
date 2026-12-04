#include "junqi/referee.hpp"
#include <limits>
#include <stdexcept>
#include <utility>

namespace jq {
Referee::Referee(Position initial, RulesConfig config)
    : position_(std::move(initial)), config_(config) {
    if (config.quietLimit <= 0 || config.totalTimeMs <= 0 ||
        position_.turn < 0 || position_.turn > 1 || position_.quiet < 0 ||
        position_.quietBySide[0] < 0 || position_.quietBySide[1] < 0)
        throw std::invalid_argument("invalid referee configuration or position");
    for (int unit : position_.cells)
        if (unit < -TYPES || unit > TYPES) throw std::invalid_argument("invalid piece encoding");
    revealFlags();
    adjudicate();
}
Referee::Referee(const std::string& bottom, const std::string& top, int first, RulesConfig config)
    : Referee(makePosition(bottom, top, first), config) {}
void Referee::recordTime(int side, std::int64_t elapsedMs) {
    if (side < 0 || side > 1 || elapsedMs < 0) throw std::invalid_argument("invalid clock charge");
    const auto max = std::numeric_limits<std::int64_t>::max();
    elapsed_[side] = elapsedMs > max - elapsed_[side] ? max : elapsed_[side] + elapsedMs;
    if (firstTimeout_ < 0 && elapsed_[side] > config_.totalTimeMs) firstTimeout_ = side;
}
void Referee::chargeTime(int side, std::int64_t elapsedMs) {
    if (side < 0 || side > 1 || elapsedMs < 0) throw std::invalid_argument("invalid clock charge");
    if (finished()) return;
    recordTime(side, elapsedMs);
    adjudicate();
}
void Referee::revealFlags() {
    bool commander[2]{false, false};
    int flag[2]{-1, -1};
    for (int s = 0; s < N; ++s) if (position_.cells[s]) {
        int side = owner(position_.cells[s]), t = type(position_.cells[s]);
        if (t == Commander) commander[side] = true;
        if (t == Flag) flag[side] = s;
    }
    for (int side = 0; side < 2; ++side)
        if (!commander[side] && flag[side] >= 0) flags_[side] = flag[side];
}
void Referee::adjudicate() {
    bool m0 = hasMove(position_, 0), m1 = hasMove(position_, 1);
    if (!m0 || !m1) {
        winner_ = !m0 && !m1 ? -1 : (m0 ? 0 : 1);
        reason_ = EndReason::NoMoves; return;
    }
    bool flag[2]{false, false};
    for (int unit : position_.cells) if (unit && type(unit) == Flag) flag[owner(unit)] = true;
    if (!flag[0] || !flag[1]) {
        winner_ = !flag[0] && !flag[1] ? -1 : (flag[0] ? 0 : 1);
        reason_ = EndReason::FlagLost; return;
    }
    if (firstTimeout_ >= 0) {
        winner_ = firstTimeout_ ^ 1; reason_ = EndReason::Timeout; return;
    }
    const int quietResult = quietWinner(position_, config_);
    if (quietResult != -2) {
        winner_ = quietResult;
        reason_ = EndReason::QuietLimit; return;
    }
    winner_ = -2; reason_ = EndReason::Ongoing;
}
RefereeResult Referee::submit(Move move, std::int64_t elapsedMs) {
    if (elapsedMs < 0) throw std::invalid_argument("negative elapsed time");
    RefereeResult result;
    result.winner = winner_; result.reason = reason_;
    if (finished()) return result;
    const int side = position_.turn;
    recordTime(side, elapsedMs);
    if (!isLegal(position_, move, side)) {
        winner_ = side ^ 1; reason_ = EndReason::IllegalMove;
        result.winner = winner_; result.reason = reason_;
        return result;
    }
    const int defender = position_.cells[move.to];
    result.event.side = side; result.event.move = move;
    result.event.result = defender ? combat(type(position_.cells[move.from]), type(defender)) : 3;
    apply(position_, move);
    revealFlags();
    adjudicate();
    result.accepted = true; result.event.flagSquares = flags_;
    result.winner = winner_; result.reason = reason_;
    return result;
}
} // namespace jq
