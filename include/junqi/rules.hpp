#pragma once
#include <array>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <vector>

namespace jq {
constexpr int N = 60, TYPES = 12;
enum Type { Commander, General, Division, Brigade, Regiment, Battalion,
            Company, Platoon, Engineer, Mine, Bomb, Flag };
inline constexpr std::array<int, TYPES> inventory{1,1,2,2,2,2,3,3,3,3,2,1};
inline constexpr std::array<int, TYPES> value{1600,1350,1050,800,600,450,330,260,400,260,800,0};
inline int row(int s) { return s / 5; }
inline int col(int s) { return s % 5; }
inline int owner(int p) { return p > 0 ? 0 : 1; }
inline int type(int p) { return std::abs(p) - 1; }
inline int piece(int side, int t) { return side == 0 ? t + 1 : -t - 1; }
bool camp(int s);
bool hq(int s);
inline bool mobile(int t) { return t >= Commander && t <= Bomb && t != Mine; }
int square(const std::string& s);
std::string coord(int s);
struct Move {
    int from = -1, to = -1;
    bool operator==(const Move& b) const { return from == b.from && to == b.to; }
    bool operator!=(const Move& b) const { return !(*this == b); }
    int code() const { return from * N + to; }
    std::string str() const;
};
Move parseMove(const std::string& s);
// Relative to attacker: 0 lost, 1 won, 2 both removed. Invalid attacks return -1.
int combat(int attack, int defend);
int firstBit(std::uint64_t x);
struct Geometry {
    std::array<std::uint64_t, N> road{}, rail{};
    std::array<std::array<int, 4>, N> straight{};
    // Precomputed shortest-path distances (respecting mountains, diagonal camps,
    // and railway topology). stepDist counts single-edge moves; railDist counts
    // minimum turns on an empty board (ordinary rail slides = 1 turn);
    // engRailDist counts minimum turns for an Engineer on an empty board.
    std::array<std::array<std::uint8_t, N>, N> stepDist{};
    std::array<std::array<std::uint8_t, N>, N> railDist{};
    std::array<std::array<std::uint8_t, N>, N> engRailDist{};
    Geometry();
};
extern const Geometry geometry;
struct Position {
    std::array<std::int8_t, N> cells{};
    // Formal platform rule: either side's quiet move increments this shared
    // count; any contact resets it. Per-side histories are compatibility data.
    int turn = 0, quiet = 0;
    std::array<int, 2> quietBySide{};
};
std::uint64_t destinations(const Position& p, int s);
std::vector<Move> legalMoves(const Position& p, int side);
bool hasMove(const Position& p, int side);
bool isLegal(const Position& p, Move move, int side);
struct Undo { std::int8_t a, b; int quiet, turn; std::array<int, 2> quietBySide{}; };
// Search primitive: callers must validate legality before applying a move.
Undo apply(Position& p, Move move);
void undo(Position& p, Move move, const Undo& prior);
bool validLayout(const std::string& layout);
Position makePosition(const std::string& bottomLayout, const std::string& topLayout, int first = 0);
// Full-board text is a referee/test utility, never a player observation format.
std::string boardText(const Position& p);
// Independent counters cannot be reconstructed from a shared quiet count.
Position parseBoard(const std::string& s, int side = 0, int quiet = 0,
                    std::array<int, 2> quietBySide = {});

enum class QuietPolicy { MoverLoses, NextLoses, Unresolved };
enum class QuietScope { Shared, PerSide };
struct RulesConfig {
    int quietLimit = 31;
    std::int64_t totalTimeMs = 1800000;
    QuietPolicy quietPolicy = QuietPolicy::MoverLoses;
    QuietScope quietScope = QuietScope::Shared;
};
int quietCount(const Position& p, int side, const RulesConfig& config);
// Any contact (win, loss or mutual removal) resets the shared counter. Also
// retain separate histories for the explicit optional PerSide profile.
void recordQuiet(Position& p, int mover, bool contact);
// Uses the last mover (p.turn ^ 1); -2 means the configured boundary is unmet
// or explicitly unresolved. Call after higher-priority adjudications.
int quietWinner(const Position& p, const RulesConfig& config);
// -2 ongoing, -1 draw, otherwise winning side. Mobility, flags, then quiet.
// Unresolved deliberately leaves the quiet boundary to the authoritative referee.
int outcome(const Position& p, const RulesConfig& config);
} // namespace jq
