#include "junqi/protocol.hpp"
#include "junqi/layout.hpp"
#include <algorithm>
#include <iomanip>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <utility>

namespace jq {
namespace {
int integer(const std::string& s, int low, int high) {
    if (s.empty()) throw std::runtime_error("empty protocol integer");
    int n = 0;
    for (char c : s) {
        if (c < '0' || c > '9' || n > (high - (c - '0')) / 10)
            throw std::runtime_error("invalid protocol integer");
        n = n * 10 + c - '0';
    }
    if (n < low || n > high) throw std::runtime_error("protocol integer outside range");
    return n;
}
void flagField(Command& command, const std::string& field) {
    if (field.size() != 2) throw std::runtime_error("invalid flag field width");
    command.flag = field;
    command.flagMissing = field != "00" && field != "A1" && field != "A3";
}
bool knownCommand(const std::string& word) {
    return word == "INFO" || word == "INFORMATION" || word == "START" ||
           word == "GO" || word == "RESULT" || word == "END";
}
std::string escaped(const std::string& s) {
    std::string out;
    for (unsigned char c : s) {
        if (c == '"' || c == '\\') { out += '\\'; out += char(c); }
        else if (c >= 32 && c < 127) out += char(c);
        else out += '?';
    }
    return out;
}
}
Command parseCommand(const std::string& line) {
    if (line.size() > 4096) throw std::runtime_error("protocol line too long");
    std::istringstream input(line);
    std::vector<std::string> t;
    for (std::string word; input >> word;) t.push_back(word);
    if (t.empty()) throw std::runtime_error("empty protocol command");
    Command c{};
    // The 2012 written protocol says "INFO 1.0", but the 2013 Harbin platform
    // binary sends "INFORMATION 1.0". Accept both spellings.
    if ((t[0] == "INFO" || t[0] == "INFORMATION") && t.size() == 2) {
        c.kind = CommandKind::Info; c.version = t[1];
        if (c.version != "1.0") throw std::runtime_error("unsupported protocol version");
    } else if (t[0] == "START" && t.size() == 4) {
        c.kind = CommandKind::Start;
        c.first = integer(t[1], 0, 1); c.seconds = integer(t[2], 1, 86400);
        c.steps = integer(t[3], 1, 10000);
    } else if (t[0] == "GO" && t.size() == 4) {
        c.kind = CommandKind::Go; c.initial = t[1] == "0000";
        if (!c.initial) {
            if (t[1].size() != 4) throw std::runtime_error("invalid move length");
            c.move = {square(t[1].substr(0, 2)), square(t[1].substr(2, 2))};
            if (c.move.from < 0 || c.move.to < 0 || c.move.from == c.move.to)
                throw std::runtime_error("invalid move coordinates");
        }
        c.result = integer(t[2], 0, 3); flagField(c, t[3]);
        if (c.initial && (c.result != 0 || c.flag != "00"))
            throw std::runtime_error("invalid opening sentinel");
    } else if (t[0] == "RESULT" && t.size() == 3) {
        c.kind = CommandKind::Result; c.result = integer(t[1], 0, 3);
        flagField(c, t[2]);
    } else if (t[0] == "END" && t.size() == 2) {
        c.kind = CommandKind::End; c.end = integer(t[1], 0, 2);
    } else throw std::runtime_error("unsupported or malformed protocol command");
    return c;
}
void StreamLogger::event(const std::string& name, const std::string& detail) {
    if (verbose_) warning(name, detail);
}
void StreamLogger::warning(const std::string& name, const std::string& detail) {
    out_ << "{\"event\":\"" << escaped(name) << "\",\"detail\":\""
         << escaped(detail) << "\"}\n";
    out_.flush();
}
ProtocolSession::ProtocolSession(const Clock& clock, Logger& logger,
        const PlayerConfig& config, DecisionFunction choose, FallbackFunction fallback)
    : clock_(clock), logger_(logger), config_(config), decide_(std::move(choose)),
      fallback_(std::move(fallback)), random_(config.seed) {
    if (!decide_ || !fallback_ || config.moveTimeMs < 1 || config.workLimit < 1)
        throw std::runtime_error("invalid player configuration");
    if (config.layoutPolicy != "random")
        throw std::runtime_error("layout policy must be random");
    rules_.quietPolicy = config.quietPolicy;
    rules_.quietScope = config.quietScope;
    for (const auto& layout : config.layoutLibrary)
        if (!validLayout(layout)) throw std::runtime_error("invalid configured layout");
}
std::string ProtocolSession::handle(const std::string& line) {
    const int64_t began = clock_.nowMs();
    struct Charge {
        const Clock& clock; int64_t start; int64_t& used;
        ~Charge() {
            const int64_t elapsed = std::max<int64_t>(0, clock.nowMs() - start);
            used = elapsed > std::numeric_limits<int64_t>::max() - used
                ? std::numeric_limits<int64_t>::max() : used + elapsed;
        }
    } charge{clock_, began, usedMs_};
    if (finished_) throw std::runtime_error("message after END");
    if (line.size() > 4096) throw std::runtime_error("protocol line too long");
    std::istringstream prefix(line); std::string word;
    if (!(prefix >> word)) return {};
    if (!knownCommand(word)) {
        // Noise may be ignored, but never echo arbitrary input into a public log.
        logger_.warning("ignored_command", "unrecognised command; no state change");
        return {};
    }
    // A malformed known command carries state: dropping it could desynchronise
    // the next turn. Only unavailable flag evidence has a defined safe fallback.
    const Command c = parseCommand(line);
    if (c.kind == CommandKind::Info) {
        if (started_) throw std::runtime_error("INFO during a game");
        return "NAME JunqiFramework_1.0";
    }
    if (c.kind == CommandKind::End) {
        finished_ = true; waitingResult_ = false;
        logger_.event("end", c.end == 0 ? "loss" : c.end == 1 ? "win" : "abnormal_or_unspecified");
        return {};
    }
    if (c.kind == CommandKind::Start) {
        if (started_) throw std::runtime_error("duplicate START");
        if (config_.strictRules && (c.seconds != 1800 || c.steps != 31))
            throw std::runtime_error("START parameters conflict with fixed document rules; explicit custom profile required");
        rules_.totalTimeMs = int64_t(c.seconds) * 1000;
        rules_.quietLimit = c.steps;
        // Start with a valid library member before optional layout optimization.
        auto library = config_.layoutLibrary.empty() ? defaultLayouts() : config_.layoutLibrary;
        if (library.empty()) throw std::runtime_error("layout library is empty");
        std::string layout = library[size_t(random_() % library.size())];
        if (config_.layoutLibrary.empty()) {
            Budget layoutBudget(clock_, began + (config_.deterministic ? 5000 : 100), 500000);
            try {
                layout = generateRandomLayout(random_, &layoutBudget);
            }
            catch (const DeadlineExceeded&) { logger_.event("layout_fallback", "budget"); }
        }
        if (!validLayout(layout)) throw std::runtime_error("layout validation failed");
        Observer next; next.reset(layout); next.board.turn = c.first;
        observer_ = std::move(next); first_ = c.first;
        started_ = true; firstGo_ = true; usedMs_ = 0;
        logger_.event("start", "seed=" + std::to_string(config_.seed) +
            " seconds=" + std::to_string(c.seconds) + " steps=" + std::to_string(c.steps) +
            " quiet_count=" + (rules_.quietScope == QuietScope::PerSide ? "per-side" : "shared") +
            " quiet_policy=" + (rules_.quietPolicy == QuietPolicy::Unresolved ? "unresolved" :
                rules_.quietPolicy == QuietPolicy::MoverLoses ? "mover" : "next"));
        return "ARRAY " + layout;
    }
    if (!started_) throw std::runtime_error("game message before START");
    if (c.kind == CommandKind::Result) {
        if (!waitingResult_) throw std::runtime_error("RESULT without a pending move");
        observer_.observe(pending_, c.result, true,
            c.flagMissing ? std::vector<std::string>{} : std::vector<std::string>{c.flag});
        waitingResult_ = false;
        if (c.flagMissing) logger_.warning("unknown_flag", "RESULT flag evidence unavailable; result applied");
        logger_.event("result", std::to_string(c.result) + " " + (c.flagMissing ? "unavailable" : c.flag));
        return {};
    }
    if (c.kind != CommandKind::Go || waitingResult_ || waitingEnd_)
        throw std::runtime_error("GO in invalid session phase");
    // The same absolute deadline covers public-event processing, fallback and
    // optional search. Mandatory observation/legality checks remain atomic.
    const int64_t remaining = std::max<int64_t>(0, rules_.totalTimeMs - usedMs_);
    const int64_t reserve = std::min<int64_t>(2000, rules_.totalTimeMs / 20);
    const int64_t available = std::max<int64_t>(0, remaining - reserve);
    int64_t allotted = config_.deterministic ? available :
        std::min<int64_t>(config_.moveTimeMs, available / 80);
    if (!config_.deterministic && config_.moveTimeMs >= 1500 && rules_.totalTimeMs >= 600000) {
        if (available <= rules_.totalTimeMs / 5) {
            allotted = std::min<int64_t>(config_.moveTimeMs, available / 75);
        } else {
            int livePieces = 0;
            bool nearHq = false;
            for (int s = 0; s < N; ++s) {
                const int cell = observer_.board.cells[s];
                if (cell == 0) continue;
                ++livePieces;
                if (cell < 0 && row(s) >= 9) nearHq = true;
                else if (cell > 0 && mobile(type(cell)) && !hq(s) && row(s) <= 2) nearHq = true;
            }
            const bool justCaptured = (!c.initial && c.result != 3);
            const bool highQuiet = (observer_.board.quiet >= 15);
            int pct = 88;
            if (c.initial || (observer_.plies < 6 && !justCaptured && !nearHq)) pct = 70;
            else if (justCaptured || nearHq || highQuiet) pct = 125;
            else if (livePieces <= 12) pct = 78;
            const int64_t targetMs = (int64_t(config_.moveTimeMs) * pct) / 100;
            const int64_t ceilingMs = std::max<int64_t>(5000, config_.moveTimeMs);
            allotted = std::min<int64_t>(targetMs, std::min<int64_t>(ceilingMs, available / 55));
        }
    }
    const int64_t deadline = began + allotted;
    Budget budget(clock_, deadline, config_.workLimit);
    if (c.initial) {
        if (!firstGo_ || first_ != 0 || observer_.plies != 0)
            throw std::runtime_error("unexpected opening sentinel");
    } else {
        if (firstGo_ && first_ == 0) throw std::runtime_error("first player missing opening sentinel");
        observer_.observe(c.move, c.result, false,
            c.flagMissing ? std::vector<std::string>{} : std::vector<std::string>{c.flag});
        if (c.flagMissing) logger_.warning("unknown_flag", "GO flag evidence unavailable; result applied");
    }
    firstGo_ = false;
    const auto legal = legalMoves(observer_.board, 0);
    if (legal.empty()) {
        waitingEnd_ = true;
        logger_.warning("no_legal_move", "await_END; protocol_has_no_PASS");
        return {};
    }
    // This injected path must stay cheap; production uses emergencyMove, never
    // a full unbudgeted heuristic pass. Even its failure cannot erase legality.
    Move selected = legal.front();
    try {
        const Move candidate = fallback_(observer_, rules_, random_);
        if (isLegal(observer_.board, candidate, 0)) selected = candidate;
        else logger_.warning("fallback", "emergency_returned_illegal_move");
    } catch (...) { logger_.warning("fallback", "emergency_exception"); }
    bool degraded = true;
    if (!budget.expired() && budget.remainingMs() > 1) {
        try {
            const Move candidate = decide_(observer_, rules_, random_, budget);
            if (isLegal(observer_.board, candidate, 0)) { selected = candidate; degraded = false; }
            else logger_.warning("fallback", "decision_returned_illegal_move");
        } catch (const DeadlineExceeded&) { logger_.warning("fallback", "deadline"); }
        catch (const std::exception&) { logger_.warning("fallback", "decision_exception"); }
        catch (...) { logger_.warning("fallback", "unknown_decision_exception"); }
    }
    // Core legality and independent transport checks. No platform prevalidation API exists.
    if (!isLegal(observer_.board, selected, 0)) throw std::runtime_error("submission failed rule validation");
    const std::string wire = selected.str();
    if (wire.size() != 4 || square(wire.substr(0, 2)) != selected.from ||
        square(wire.substr(2, 2)) != selected.to || selected.from == selected.to ||
        observer_.board.cells[selected.from] <= 0 || observer_.board.turn != 0)
        throw std::runtime_error("submission failed adapter validation");
    pending_ = selected; waitingResult_ = true;
    logger_.event("decision", "move=" + wire + " work=" + std::to_string(budget.work()) +
        " elapsed_ms=" + std::to_string(clock_.nowMs() - began) + " fallback=" + (degraded ? "1" : "0"));
    return "BESTMOVE " + wire;
}
}
