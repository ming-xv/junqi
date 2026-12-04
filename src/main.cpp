#include "junqi/protocol.hpp"
#include "junqi/strategy.hpp"
#include <chrono>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <memory>
#include <random>
#include <sstream>
#include <stdexcept>
#include <string>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace {

struct SteadyClock final : jq::Clock {
    int64_t nowMs() const override {
        using namespace std::chrono;
        return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
    }
};

struct AppOptions {
    std::string mode = "heuristic"; // "heuristic" | "random"
    jq::PlayerConfig player;
    bool stats = false;
    bool silentStderr = false;
    bool seedSet = false;
};

bool stderrSharesStdout() {
#ifdef _WIN32
    HANDLE hOut = GetStdHandle(STD_OUTPUT_HANDLE);
    HANDLE hErr = GetStdHandle(STD_ERROR_HANDLE);
    return hOut != INVALID_HANDLE_VALUE && hOut == hErr;
#else
    return false;
#endif
}

std::string trim(std::string s) {
    const auto a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return {};
    const auto b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}

void applyKeyValue(AppOptions& opt, const std::string& key, const std::string& val) {
    if (key == "mode") opt.mode = val;
    else if (key == "seed") {
        if (val == "auto") { opt.seedSet = false; }
        else { opt.player.seed = std::stoull(val); opt.seedSet = true; }
    }
    else if (key == "time-ms") opt.player.moveTimeMs = std::stoi(val);
    else if (key == "work") opt.player.workLimit = std::stoull(val);
    else if (key == "nodes" || key == "samples" || key == "depth") {
        // Accepted for arena/search-engine CLI compatibility (unused by simple baselines).
        (void)std::stoull(val);
    }
    else if (key == "layout-library") {
        std::ifstream lib(val);
        if (!lib) throw std::runtime_error("cannot open layout-library: " + val);
        for (std::string l; std::getline(lib, l);) {
            l = trim(l);
            if (!l.empty() && l.front() != '#') opt.player.layoutLibrary.push_back(l);
        }
    }
    else if (key == "deterministic") opt.player.deterministic = (val == "1" || val == "true");
    else if (key == "strict-rules") opt.player.strictRules = (val == "1" || val == "true");
    else if (key == "stats") opt.stats = (val == "1" || val == "true");
    else if (key == "silent-stderr") opt.silentStderr = (val == "1" || val == "true");
    else if (key == "quiet-policy") {
        if (val == "mover") opt.player.quietPolicy = jq::QuietPolicy::MoverLoses;
        else if (val == "next") opt.player.quietPolicy = jq::QuietPolicy::NextLoses;
        else if (val == "unresolved") opt.player.quietPolicy = jq::QuietPolicy::Unresolved;
        else throw std::runtime_error("unknown quiet-policy: " + val);
    }
    else if (key == "quiet-count") {
        if (val == "shared") opt.player.quietScope = jq::QuietScope::Shared;
        else if (val == "per-side") opt.player.quietScope = jq::QuietScope::PerSide;
        else throw std::runtime_error("unknown quiet-count: " + val);
    }
    else throw std::runtime_error("unknown config key: " + key);
}

void loadIniIfPresent(AppOptions& opt, const std::string& path, bool required) {
    std::ifstream in(path);
    if (!in) {
        if (required) throw std::runtime_error("cannot open config file: " + path);
        return;
    }
    for (std::string line; std::getline(in, line);) {
        const auto hash = line.find('#');
        if (hash != std::string::npos) line.resize(hash);
        const auto semi = line.find(';');
        if (semi != std::string::npos) line.resize(semi);
        line = trim(line);
        if (line.empty() || line.front() == '[') continue;
        const auto eq = line.find('=');
        if (eq == std::string::npos) throw std::runtime_error("invalid config line: " + line);
        applyKeyValue(opt, trim(line.substr(0, eq)), trim(line.substr(eq + 1)));
    }
}

void printHelp() {
    std::cout
        << "Junqi Public-Information Framework (Protocol 1.0)\n"
        << "Options:\n"
        << "  --config FILE            Load key=value settings from an INI file\n"
        << "  --mode heuristic|random  Built-in baseline strategy (default: heuristic)\n"
        << "  --seed N|auto            RNG seed (default: auto, or 1 if --deterministic)\n"
        << "  --time-ms N              Per-move time budget in ms (default: 1000)\n"
        << "  --work N                 Per-move work budget (default: 250000)\n"
        << "  --quiet-policy mover|next|unresolved\n"
        << "  --quiet-count shared|per-side\n"
        << "  --strict-rules 0|1       Enforce fixed 1800s/31-step rules (default: 0)\n"
        << "  --deterministic          Fixed seed & deterministic timing behavior\n"
        << "  --stats                  Emit JSON performance events to stderr\n"
        << "  --silent-stderr 0|1      Suppress all stderr output (safe for merged pipes)\n";
}

} // namespace

int main(int argc, char** argv) {
    try {
        AppOptions opt;
        // When launched with no arguments (e.g. by a competition GUI platform),
        // default to silentStderr=true and auto-load adjacent player.ini if present.
        if (argc == 1) {
            opt.silentStderr = true;
            loadIniIfPresent(opt, "player.ini", false);
        }

        for (int i = 1; i < argc; ++i) {
            const std::string arg = argv[i];
            if (arg == "--help" || arg == "-h") {
                printHelp();
                return 0;
            }
            if (arg == "--deterministic") { opt.player.deterministic = true; continue; }
            if (arg == "--stats") { opt.stats = true; continue; }
            if (arg.rfind("--", 0) != 0) throw std::runtime_error("unexpected argument: " + arg);

            std::string key = arg.substr(2);
            std::string val;
            const auto eq = key.find('=');
            if (eq != std::string::npos) {
                val = key.substr(eq + 1);
                key = key.substr(0, eq);
            } else {
                if (i + 1 >= argc) throw std::runtime_error("missing value for " + arg);
                val = argv[++i];
            }
            if (key == "config") loadIniIfPresent(opt, val, true);
            else applyKeyValue(opt, key, val);
        }

        if (opt.mode != "heuristic" && opt.mode != "random") {
            throw std::runtime_error("unsupported mode: " + opt.mode);
        }
        if (!opt.seedSet) {
            opt.player.seed = opt.player.deterministic
                ? 1ULL
                : static_cast<uint64_t>(std::random_device{}());
        }
        if (stderrSharesStdout()) {
            opt.silentStderr = true;
        }

        SteadyClock clock;
        jq::NullLogger nullLogger;
        jq::StreamLogger streamLogger(std::cerr, opt.stats);
        jq::Logger& logger = opt.silentStderr ? static_cast<jq::Logger&>(nullLogger)
                                              : static_cast<jq::Logger&>(streamLogger);

        jq::DecisionFunction decide = [&](const jq::Observer& obs, const jq::RulesConfig& rules,
                                          std::mt19937_64& rng, jq::Budget& budget) -> jq::Move {
            if (opt.mode == "random") return jq::chooseRandomMove(obs, rules, rng);
            return jq::chooseHeuristicMove(obs, rules, rng, budget);
        };
        jq::FallbackFunction fallback = [](const jq::Observer& obs, const jq::RulesConfig& rules,
                                           std::mt19937_64& rng) -> jq::Move {
            return jq::chooseRandomMove(obs, rules, rng);
        };

        jq::ProtocolSession session(clock, logger, opt.player, decide, fallback);
        for (std::string line; std::getline(std::cin, line);) {
            const std::string reply = session.handle(line);
            if (!reply.empty()) {
                std::cout << reply << '\n' << std::flush;
            }
            if (session.finished()) break;
        }
        return 0;
    } catch (const std::exception& e) {
        if (!stderrSharesStdout()) {
            std::cerr << "JunqiFramework error: " << e.what() << '\n';
        }
        return 2;
    }
}
