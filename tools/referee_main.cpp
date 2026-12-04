// Local test/referee protocol only. This executable is never linked into player.
#include "junqi/referee.hpp"
#include <iostream>
#include <memory>
#include <sstream>
#include <stdexcept>

namespace {
jq::QuietPolicy policy(const std::string& s) {
    if (s == "mover") return jq::QuietPolicy::MoverLoses;
    if (s == "next") return jq::QuietPolicy::NextLoses;
    throw std::runtime_error("local referee requires explicit mover or next quiet policy");
}
jq::QuietScope scope(const std::string& s) {
    if (s == "shared") return jq::QuietScope::Shared;
    if (s == "per-side") return jq::QuietScope::PerSide;
    throw std::runtime_error("invalid local quiet count scope");
}
void state(const jq::Referee& ref, jq::QuietScope countScope, const jq::RefereeResult* event = nullptr) {
    std::cout << "{\"winner\":" << ref.result() << ",\"reason\":" << int(ref.reason())
              << ",\"turn\":" << ref.position().turn << ",\"quiet\":" << ref.position().quiet
              << ",\"quiet_by_side\":[" << ref.position().quietBySide[0] << ',' << ref.position().quietBySide[1] << ']'
              << ",\"quiet_scope\":\"" << (countScope == jq::QuietScope::PerSide ? "per-side" : "shared") << '"'
              << ",\"elapsed\":[" << ref.elapsed()[0] << ',' << ref.elapsed()[1]
              << "],\"flags\":[" << ref.revealedFlags()[0] << ',' << ref.revealedFlags()[1] << ']';
    if (event) std::cout << ",\"accepted\":" << (event->accepted ? "true" : "false")
                        << ",\"result\":" << event->event.result;
    std::cout << "}\n" << std::flush;
}
}
int main() {
    std::unique_ptr<jq::Referee> referee;
    jq::QuietScope activeScope = jq::QuietScope::Shared;
    for (std::string line; std::getline(std::cin, line);) {
        try {
            std::istringstream in(line); std::string command; in >> command;
            if (command == "INIT" || command == "LOAD") {
                std::string a, b, mode, countMode, trailing; int side = 0, quiet = 0;
                jq::RulesConfig rules;
                if (command == "INIT") {
                    if (!(in >> a >> b >> side >> rules.totalTimeMs >> rules.quietLimit >> mode))
                        throw std::runtime_error("bad INIT");
                    rules.quietPolicy = policy(mode);
                    rules.quietScope = jq::QuietScope::Shared;
                    if (in >> countMode) rules.quietScope = scope(countMode);
                    if (in >> trailing) throw std::runtime_error("unexpected INIT field");
                    referee.reset(new jq::Referee(a, b, side, rules));
                } else {
                    if (!(in >> a >> side >> quiet >> rules.totalTimeMs >> rules.quietLimit >> mode))
                        throw std::runtime_error("bad LOAD");
                    rules.quietPolicy = policy(mode);
                    // Legacy LOAD fixtures supplied only the shared count.
                    // Independent histories cannot be recovered from that count.
                    rules.quietScope = jq::QuietScope::Shared;
                    std::array<int, 2> quietBySide{{0, 0}};
                    if (in >> countMode) {
                        rules.quietScope = scope(countMode);
                        if (rules.quietScope == jq::QuietScope::PerSide &&
                            (!(in >> quietBySide[0] >> quietBySide[1]) || quietBySide[0] < 0 || quietBySide[1] < 0))
                            throw std::runtime_error("per-side LOAD needs both independent counts");
                    }
                    if (in >> trailing) throw std::runtime_error("unexpected LOAD field");
                    referee.reset(new jq::Referee(jq::parseBoard(a, side, quiet, quietBySide), rules));
                }
                activeScope = rules.quietScope;
                state(*referee, activeScope);
            } else if (command == "MOVE") {
                int side; std::string move; int64_t elapsed;
                if (!referee || !(in >> side >> move >> elapsed) || side != referee->position().turn)
                    throw std::runtime_error("bad MOVE");
                const auto event = referee->submit(jq::parseMove(move), elapsed);
                state(*referee, activeScope, &event);
            } else if (command == "TIME") {
                int side; int64_t elapsed;
                if (!referee || !(in >> side >> elapsed)) throw std::runtime_error("bad TIME");
                referee->chargeTime(side, elapsed); state(*referee, activeScope);
            } else if (command == "STATE") {
                if (!referee) throw std::runtime_error("not initialized");
                state(*referee, activeScope);
            } else if (command == "COMBAT") {
                int a, d; if (!(in >> a >> d)) throw std::runtime_error("bad COMBAT");
                std::cout << "{\"result\":" << jq::combat(a, d) << "}\n" << std::flush;
            } else if (command == "LEGALBOARD") {
                int side; std::string board;
                if (!(in >> side >> board)) throw std::runtime_error("bad LEGALBOARD");
                auto moves = jq::legalMoves(jq::parseBoard(board, side), side);
                std::cout << "{\"moves\":[";
                for (size_t i = 0; i < moves.size(); ++i)
                    std::cout << (i ? "," : "") << '"' << moves[i].str() << '"';
                std::cout << "]}\n" << std::flush;
            } else if (command == "QUIT") return 0;
            else throw std::runtime_error("unknown local referee command");
        } catch (const std::exception&) {
            std::cout << "{\"error\":\"invalid local referee request\"}\n" << std::flush;
        }
    }
}
