#include "junqi/rules.hpp"
#include <limits>
#include <stdexcept>

namespace jq {
bool camp(int s) {
    switch (s) {
    case 11: case 13: case 17: case 21: case 23:
    case 36: case 38: case 42: case 46: case 48: return true;
    default: return false;
    }
}
bool hq(int s) { return s == 1 || s == 3 || s == 56 || s == 58; }
int square(const std::string& s) {
    return s.size() == 2 && s[0] >= 'A' && s[0] <= 'L' && s[1] >= '0' && s[1] <= '4'
        ? (s[0] - 'A') * 5 + s[1] - '0' : -1;
}
std::string coord(int s) {
    if (s < 0 || s >= N) throw std::invalid_argument("square out of range");
    return std::string{char('A' + row(s)), char('0' + col(s))};
}
std::string Move::str() const {
    if (from == to) throw std::invalid_argument("move must change square");
    return coord(from) + coord(to);
}
Move parseMove(const std::string& s) {
    if (s.size() != 4) return {};
    int from = square(s.substr(0, 2)), to = square(s.substr(2, 2));
    if (from < 0 || to < 0 || from == to) return {};
    return {from, to};
}
int combat(int attack, int defend) {
    // Literal transcription of document table 1, transposed to attacker rows.
    // Columns: commander, general, division, brigade, regiment, battalion,
    // company, platoon, engineer, mine, bomb, flag. Mine/flag cannot attack.
    static constexpr int table[TYPES][TYPES] = {
        { 2, 1, 1, 1, 1, 1, 1, 1, 1, 0, 2, 1},
        { 0, 2, 1, 1, 1, 1, 1, 1, 1, 0, 2, 1},
        { 0, 0, 2, 1, 1, 1, 1, 1, 1, 0, 2, 1},
        { 0, 0, 0, 2, 1, 1, 1, 1, 1, 0, 2, 1},
        { 0, 0, 0, 0, 2, 1, 1, 1, 1, 0, 2, 1},
        { 0, 0, 0, 0, 0, 2, 1, 1, 1, 0, 2, 1},
        { 0, 0, 0, 0, 0, 0, 2, 1, 1, 0, 2, 1},
        { 0, 0, 0, 0, 0, 0, 0, 2, 1, 0, 2, 1},
        { 0, 0, 0, 0, 0, 0, 0, 0, 2, 1, 2, 1},
        {-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1},
        { 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2},
        {-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1}
    };
    return attack >= 0 && attack < TYPES && defend >= 0 && defend < TYPES
        ? table[attack][defend] : -1;
}
int firstBit(std::uint64_t x) {
    if (!x) throw std::invalid_argument("firstBit requires nonzero mask");
#if defined(__GNUC__) || defined(__clang__)
    return __builtin_ctzll(x);
#else
    int n = 0;
    while (!(x & 1)) { x >>= 1; ++n; }
    return n;
#endif
}
Geometry::Geometry() {
    for (auto& dirs : straight) dirs.fill(-1);
    auto edge = [&](int a, int b, bool isRail) {
        road[a] |= 1ULL << b; road[b] |= 1ULL << a;
        if (isRail) { rail[a] |= 1ULL << b; rail[b] |= 1ULL << a; }
    };
    // Topology from the diagram: four horizontal railway rows, two long
    // outer rails, and the central F2-G2 bridge. F1-G1/F3-G3 do not exist.
    for (int r = 0; r < 12; ++r) for (int c = 0; c < 5; ++c) {
        const int s = r * 5 + c;
        if (c < 4) edge(s, s + 1, r == 1 || r == 5 || r == 6 || r == 10);
        if (r < 11 && !(r == 5 && (c == 1 || c == 3))) {
            bool railway = (c == 0 || c == 4) && r >= 1 && r <= 9;
            if (r == 5 && c == 2) railway = true;
            edge(s, s + 5, railway);
        }
        for (int dc : {-1, 1}) if (r < 11 && c + dc >= 0 && c + dc < 5) {
            const int t = (r + 1) * 5 + c + dc;
            if (camp(s) || camp(t)) edge(s, t, false);
        }
    }
    for (int s = 0; s < N; ++s) {
        std::uint64_t bits = rail[s];
        while (bits) {
            int t = firstBit(bits); bits &= bits - 1;
            int dir = t == s - 5 ? 0 : t == s + 5 ? 1 : t == s - 1 ? 2 : 3;
            straight[s][dir] = t;
        }
    }
    // Precompute exact topological shortest-path tables on an empty board:
    // 1) stepDist: road/camp/bridge single-step hops
    // 2) railDist: ordinary piece turns (road + straight rail slides)
    // 3) engRailDist: engineer turns (road + arbitrary rail component hops)
    std::array<std::uint64_t, N> ordReach{}, engReach{};
    for (int s = 0; s < N; ++s) {
        std::uint64_t r = road[s];
        for (int d = 0; d < 4; ++d)
            for (int t = straight[s][d]; t >= 0; t = straight[t][d]) r |= 1ULL << t;
        ordReach[s] = r & ~(1ULL << s);

        std::uint64_t er = road[s];
        if (rail[s]) {
            std::uint64_t vis = 1ULL << s, front = 1ULL << s;
            while (front) {
                int at = firstBit(front); front &= front - 1;
                std::uint64_t nxt = rail[at] & ~vis;
                vis |= nxt; front |= nxt; er |= nxt;
            }
        }
        engReach[s] = er & ~(1ULL << s);
    }
    auto bfsTable = [](const std::array<std::uint64_t, N>& adj,
                       std::array<std::array<std::uint8_t, N>, N>& dist) {
        for (int s = 0; s < N; ++s) {
            dist[s].fill(255);
            std::array<int, N> q{}; int head = 0, tail = 0;
            dist[s][s] = 0; q[tail++] = s;
            while (head < tail) {
                int at = q[head++];
                std::uint64_t m = adj[at];
                while (m) {
                    int to = firstBit(m); m &= m - 1;
                    if (dist[s][to] == 255) {
                        dist[s][to] = static_cast<std::uint8_t>(dist[s][at] + 1);
                        q[tail++] = to;
                    }
                }
            }
        }
    };
    bfsTable(road, stepDist);
    bfsTable(ordReach, railDist);
    bfsTable(engReach, engRailDist);
}
const Geometry geometry{};
std::uint64_t destinations(const Position& p, int s) {
    if (s < 0 || s >= N) return 0;
    const int unit = p.cells[s];
    if (!unit || !mobile(type(unit)) || hq(s)) return 0;
    const int side = owner(unit);
    std::uint64_t result = geometry.road[s];
    if (type(unit) == Engineer) {
        std::uint64_t visited = 1ULL << s, front = 1ULL << s;
        while (front) {
            int at = firstBit(front); front &= front - 1;
            std::uint64_t next = geometry.rail[at] & ~visited;
            while (next) {
                int t = firstBit(next); next &= next - 1; visited |= 1ULL << t;
                result |= 1ULL << t;
                if (!p.cells[t]) front |= 1ULL << t;
            }
        }
    } else {
        for (int d = 0; d < 4; ++d)
            for (int t = geometry.straight[s][d]; t >= 0; t = geometry.straight[t][d]) {
                result |= 1ULL << t;
                if (p.cells[t]) break;
            }
    }
    result &= ~(1ULL << s);
    std::uint64_t scan = result;
    while (scan) {
        int t = firstBit(scan); scan &= scan - 1;
        if (p.cells[t] && (owner(p.cells[t]) == side || camp(t))) result &= ~(1ULL << t);
    }
    return result;
}
std::vector<Move> legalMoves(const Position& p, int side) {
    std::vector<Move> result;
    if (side < 0 || side > 1) return result;
    result.reserve(128);
    for (int s = 0; s < N; ++s) if (p.cells[s] && owner(p.cells[s]) == side) {
        std::uint64_t bits = destinations(p, s);
        while (bits) { int t = firstBit(bits); bits &= bits - 1; result.push_back({s, t}); }
    }
    return result;
}
bool hasMove(const Position& p, int side) {
    if (side < 0 || side > 1) return false;
    for (int s = 0; s < N; ++s)
        if (p.cells[s] && owner(p.cells[s]) == side && destinations(p, s)) return true;
    return false;
}
bool isLegal(const Position& p, Move m, int side) {
    return side >= 0 && side <= 1 && m.from >= 0 && m.from < N && m.to >= 0 && m.to < N &&
           p.cells[m.from] && owner(p.cells[m.from]) == side &&
           (destinations(p, m.from) & (1ULL << m.to));
}
Undo apply(Position& p, Move m) {
    if (m.from < 0 || m.from >= N || m.to < 0 || m.to >= N || m.from == m.to ||
        !p.cells[m.from] || !mobile(type(p.cells[m.from])) ||
        (p.cells[m.to] && owner(p.cells[m.from]) == owner(p.cells[m.to])))
        throw std::invalid_argument("apply requires a legal move");
    Undo prior{p.cells[m.from], p.cells[m.to], p.quiet, p.turn, p.quietBySide};
    int result = prior.b ? combat(type(prior.a), type(prior.b)) : 3;
    if (result < 0) throw std::invalid_argument("invalid combat in apply");
    p.cells[m.from] = 0;
    if (result == 1 || result == 3) p.cells[m.to] = prior.a;
    else if (result == 2) p.cells[m.to] = 0;
    recordQuiet(p, p.turn, prior.b != 0);
    p.turn ^= 1;
    return prior;
}
void undo(Position& p, Move m, const Undo& prior) {
    p.cells[m.from] = prior.a; p.cells[m.to] = prior.b;
    p.quiet = prior.quiet; p.turn = prior.turn; p.quietBySide = prior.quietBySide;
}
bool validLayout(const std::string& a) {
    if (a.size() != 25) return false;
    std::array<int, TYPES> counts{};
    int i = 0;
    for (int s = 30; s < N; ++s) if (!camp(s)) {
        int t = a[i++] - 'a';
        if (t < 0 || t >= TYPES) return false;
        ++counts[t];
        if (t == Flag && !hq(s)) return false;
        if (t == Mine && row(s) < 10) return false;
        if (t == Bomb && row(s) == 6) return false;
    }
    return counts == inventory;
}
Position makePosition(const std::string& bottom, const std::string& top, int first) {
    if (!validLayout(bottom) || !validLayout(top) || first < 0 || first > 1)
        throw std::invalid_argument("invalid initial layout or first side");
    Position p; p.turn = first;
    int i = 0;
    for (int s = 30; s < N; ++s) if (!camp(s)) {
        p.cells[s] = std::int8_t(piece(0, bottom[i] - 'a'));
        p.cells[N - 1 - s] = std::int8_t(piece(1, top[i] - 'a'));
        ++i;
    }
    return p;
}
std::string boardText(const Position& p) {
    std::string s; s.reserve(N);
    for (int unit : p.cells)
        s += unit == 0 ? '.' : unit > 0 ? char('a' + type(unit)) : char('A' + type(unit));
    return s;
}
Position parseBoard(const std::string& text, int side, int quiet, std::array<int, 2> quietBySide) {
    if (text.size() != N || side < 0 || side > 1 || quiet < 0 ||
        quietBySide[0] < 0 || quietBySide[1] < 0)
        throw std::invalid_argument("invalid board size, turn or quiet count");
    Position p; p.turn = side; p.quiet = quiet; p.quietBySide = quietBySide;
    for (int s = 0; s < N; ++s) {
        char c = text[s];
        if (c >= 'a' && c <= 'l') p.cells[s] = std::int8_t(c - 'a' + 1);
        else if (c >= 'A' && c <= 'L') p.cells[s] = std::int8_t(-int(c - 'A' + 1));
        else if (c != '.') throw std::invalid_argument("invalid board character");
    }
    return p;
}
int quietCount(const Position& p, int side, const RulesConfig& config) {
    if (side < 0 || side > 1) throw std::invalid_argument("invalid quiet counter side");
    return config.quietScope == QuietScope::PerSide ? p.quietBySide[side] : p.quiet;
}
void recordQuiet(Position& p, int mover, bool contact) {
    if (mover < 0 || mover > 1) throw std::invalid_argument("invalid quiet counter mover");
    const auto increment = [](int count) {
        return count < std::numeric_limits<int>::max() ? count + 1 : count;
    };
    p.quiet = contact ? 0 : increment(p.quiet);
    p.quietBySide[mover] = contact ? 0 : increment(p.quietBySide[mover]);
}
int quietWinner(const Position& p, const RulesConfig& config) {
    const int mover = p.turn ^ 1;
    if (config.quietLimit > 0 && quietCount(p, mover, config) >= config.quietLimit) {
        if (config.quietPolicy == QuietPolicy::MoverLoses) return p.turn;
        if (config.quietPolicy == QuietPolicy::NextLoses) return mover;
    }
    return -2;
}
int outcome(const Position& p, const RulesConfig& config) {
    bool m0 = hasMove(p, 0), m1 = hasMove(p, 1);
    if (!m0 || !m1) return !m0 && !m1 ? -1 : (m0 ? 0 : 1);
    bool f0 = false, f1 = false;
    for (int unit : p.cells) { f0 |= unit == piece(0, Flag); f1 |= unit == piece(1, Flag); }
    if (!f0 || !f1) return !f0 && !f1 ? -1 : (f0 ? 0 : 1);
    return quietWinner(p, config);
}
} // namespace jq
