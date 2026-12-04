#include "junqi/belief.hpp"
#include "junqi/layout.hpp"
#include "junqi/observation.hpp"
#include "junqi/protocol.hpp"
#include "junqi/referee.hpp"
#include "junqi/rules.hpp"
#include "junqi/strategy.hpp"
#include <cassert>
#include <iostream>
#include <random>
#include <string>

namespace {

struct FakeClock final : jq::Clock {
    int64_t t = 0;
    int64_t nowMs() const override { return t; }
};

void testRulesAndCombat() {
    assert(jq::combat(jq::Commander, jq::General) == 1);
    assert(jq::combat(jq::General, jq::Commander) == 0);
    assert(jq::combat(jq::Division, jq::Division) == 2);
    assert(jq::combat(jq::Engineer, jq::Mine) == 1);
    assert(jq::combat(jq::Commander, jq::Mine) == 0);
    assert(jq::combat(jq::Bomb, jq::Commander) == 2);
    assert(jq::combat(jq::Bomb, jq::Mine) == 2);
    assert(jq::combat(jq::Platoon, jq::Flag) == 1);
    std::cout << "PASS rules & combat\n";
}

void testRandomLayouts() {
    std::mt19937_64 rng(2026);
    for (int i = 0; i < 200; ++i) {
        const std::string l = jq::generateRandomLayout(rng);
        assert(jq::validLayout(l));
        assert(jq::validLayout(jq::mirrorLayout(l)));
    }
    std::cout << "PASS random layouts (200x)\n";
}

void testRefereeAndObserver() {
    std::mt19937_64 rng(42);
    const std::string la = jq::generateRandomLayout(rng);
    const std::string lb = jq::generateRandomLayout(rng);
    jq::RulesConfig rules;
    rules.quietPolicy = jq::QuietPolicy::MoverLoses;
    rules.quietScope = jq::QuietScope::Shared;

    jq::Referee ref(la, lb, 0, rules);
    jq::Observer obsA, obsB;
    obsA.reset(la); obsA.board.turn = 0;
    obsB.reset(lb); obsB.board.turn = 1;

    FakeClock clk;
    for (int ply = 0; ply < 40 && ref.result() == -1; ++ply) {
        const int side = ref.position().turn;
        jq::Observer& cur = (side == 0) ? obsA : obsB;
        jq::Observer& opp = (side == 0) ? obsB : obsA;
        jq::Budget budget(clk, 1000, 100000);
        const jq::Move m = jq::chooseHeuristicMove(cur, rules, rng, budget);
        const auto rotSq = [](int s) { return 59 - s; };
        const auto rotMove = [](jq::Move mv) { return jq::Move{59 - mv.from, 59 - mv.to}; };
        const jq::Move refMove = (side == 0) ? m : rotMove(m);
        const auto res = ref.submit(refMove, 10);
        assert(res.accepted);
        std::vector<std::string> flagsA, flagsB;
        const auto sqStr = [](int s) { return std::string{char('A' + jq::row(s)), char('0' + jq::col(s))}; };
        if (ref.revealedFlags()[1] >= 0) flagsA.push_back(sqStr(ref.revealedFlags()[1]));
        if (ref.revealedFlags()[0] >= 0) flagsB.push_back(sqStr(rotSq(ref.revealedFlags()[0])));
        cur.observe(m, res.event.result, true, (side == 0) ? flagsA : flagsB);
        opp.observe(rotMove(m), res.event.result, false, (side == 0) ? flagsB : flagsA);
    }
    std::cout << "PASS referee + dual observer sync\n";
}

void testProtocolSession() {
    FakeClock clk;
    jq::NullLogger log;
    jq::PlayerConfig cfg;
    cfg.seed = 7;
    cfg.deterministic = true;
    jq::ProtocolSession session(
        clk, log, cfg,
        [](const jq::Observer& o, const jq::RulesConfig& r, std::mt19937_64& g, jq::Budget& b) {
            return jq::chooseHeuristicMove(o, r, g, b);
        },
        [](const jq::Observer& o, const jq::RulesConfig& r, std::mt19937_64& g) {
            return jq::chooseRandomMove(o, r, g);
        });

    assert(session.handle("INFO 1.0") == "NAME JunqiFramework_1.0");
    const std::string arr = session.handle("START 0 1800 31");
    assert(arr.rfind("ARRAY ", 0) == 0);
    assert(jq::validLayout(arr.substr(6)));
    const std::string bm = session.handle("GO 0000 0 00");
    assert(bm.rfind("BESTMOVE ", 0) == 0);
    const jq::Move chosen = jq::parseMove(bm.substr(9));
    const bool isAttack = session.observation().board.cells[static_cast<std::size_t>(chosen.to)] < 0;
    assert(session.handle(isAttack ? "RESULT 1 00" : "RESULT 3 00").empty());
    assert(session.handle("END 1").empty());
    assert(session.finished());
    std::cout << "PASS protocol session\n";
}

} // namespace

int main() {
    testRulesAndCombat();
    testRandomLayouts();
    testRefereeAndObserver();
    testProtocolSession();
    std::cout << "ALL FRAMEWORK TESTS PASSED\n";
    return 0;
}
