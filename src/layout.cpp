#include "junqi/layout.hpp"
#include "junqi/rules.hpp"
#include <algorithm>
#include <array>
#include <stdexcept>

namespace jq {

std::string mirrorLayout(const std::string& layout) {
    if (layout.size() != 25) throw std::invalid_argument("layout must have 25 characters");
    std::array<char, N> at{};
    int idx = 0;
    for (int s = 30; s < N; ++s) {
        if (!camp(s)) at[static_cast<std::size_t>(s)] = layout[static_cast<std::size_t>(idx++)];
    }
    std::string mirrored;
    mirrored.reserve(25);
    for (int s = 30; s < N; ++s) {
        if (!camp(s)) {
            mirrored.push_back(at[static_cast<std::size_t>(row(s) * 5 + (4 - col(s)))]);
        }
    }
    return mirrored;
}

std::vector<std::string> defaultLayouts() {
    const std::string base = "aibhcdedkfkcieigjfghjljhg";
    if (!validLayout(base)) throw std::runtime_error("invalid built-in baseline layout");
    return {base, mirrorLayout(base)};
}

std::string generateRandomLayout(std::mt19937_64& rng, Budget* budget) {
    // Map the 25 non-camp own squares (rows 6..11).
    std::vector<int> slots;
    slots.reserve(25);
    for (int s = 30; s < N; ++s) {
        if (!camp(s)) slots.push_back(s);
    }

    if (budget && !budget->consume()) {
        const auto defs = defaultLayouts();
        return defs[static_cast<std::size_t>(rng() % defs.size())];
    }

    std::array<char, 25> placed{};
    placed.fill('\0');

    // 1. Place Flag ('l') in one of the two own HQs (row 11, col 1 or col 3).
    std::vector<int> hqIdx;
    for (int i = 0; i < 25; ++i) {
        if (hq(slots[static_cast<std::size_t>(i)])) hqIdx.push_back(i);
    }
    const int flagSlot = hqIdx[static_cast<std::size_t>(rng() % hqIdx.size())];
    placed[static_cast<std::size_t>(flagSlot)] = char('a' + Flag);

    // 2. Place 3 Mines ('j') in the back two rows (row 10 or 11), excluding the Flag slot.
    std::vector<int> backIdx;
    for (int i = 0; i < 25; ++i) {
        if (placed[static_cast<std::size_t>(i)] == '\0' && row(slots[static_cast<std::size_t>(i)]) >= 10) {
            backIdx.push_back(i);
        }
    }
    std::shuffle(backIdx.begin(), backIdx.end(), rng);
    for (int k = 0; k < 3; ++k) {
        placed[static_cast<std::size_t>(backIdx[static_cast<std::size_t>(k)])] = char('a' + Mine);
    }

    // 3. Place 2 Bombs ('k') anywhere except the front row (row 6).
    std::vector<int> nonFrontIdx;
    for (int i = 0; i < 25; ++i) {
        if (placed[static_cast<std::size_t>(i)] == '\0' && row(slots[static_cast<std::size_t>(i)]) >= 7) {
            nonFrontIdx.push_back(i);
        }
    }
    std::shuffle(nonFrontIdx.begin(), nonFrontIdx.end(), rng);
    for (int k = 0; k < 2; ++k) {
        placed[static_cast<std::size_t>(nonFrontIdx[static_cast<std::size_t>(k)])] = char('a' + Bomb);
    }

    // 4. Fill remaining 19 squares with the remaining mobile pieces.
    constexpr std::array<int, TYPES> kPieceCounts = {1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 2, 1};
    std::vector<char> rest;
    rest.reserve(19);
    for (int t = 0; t < TYPES; ++t) {
        if (t == Flag || t == Mine || t == Bomb) continue;
        for (int c = 0; c < kPieceCounts[static_cast<std::size_t>(t)]; ++c) {
            rest.push_back(char('a' + t));
        }
    }
    std::shuffle(rest.begin(), rest.end(), rng);
    std::size_t rIdx = 0;
    for (int i = 0; i < 25; ++i) {
        if (placed[static_cast<std::size_t>(i)] == '\0') {
            placed[static_cast<std::size_t>(i)] = rest[rIdx++];
        }
    }

    std::string out(placed.begin(), placed.end());
    if (!validLayout(out)) {
        const auto defs = defaultLayouts();
        return defs[static_cast<std::size_t>(rng() % defs.size())];
    }
    return out;
}

} // namespace jq
