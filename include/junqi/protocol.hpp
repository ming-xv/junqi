#pragma once
#include "junqi/budget.hpp"
#include "junqi/observation.hpp"
#include "junqi/rules.hpp"
#include <functional>
#include <iosfwd>
#include <random>
#include <string>
#include <vector>

namespace jq {
enum class CommandKind { Info, Start, Go, Result, End };
struct Command {
    CommandKind kind;
    int first = 0, seconds = 1800, steps = 31, result = 0, end = 2;
    bool initial = false;
    // An unrecognised two-character flag field is missing evidence, not "00".
    bool flagMissing = false;
    Move move;
    std::string flag = "00", version;
};
Command parseCommand(const std::string&);
class Logger {
public:
    virtual ~Logger() = default;
    // Only whitelisted public event summaries and performance metadata enter here.
    virtual void event(const std::string& name, const std::string& detail) = 0;
    virtual void warning(const std::string& name, const std::string& detail) { event(name, detail); }
};
class NullLogger final : public Logger {
public: void event(const std::string&, const std::string&) override {}
};
class StreamLogger final : public Logger {
    std::ostream& out_;
    bool verbose_;
public:
    explicit StreamLogger(std::ostream& out, bool verbose = true) : out_(out), verbose_(verbose) {}
    void event(const std::string&, const std::string&) override;
    void warning(const std::string&, const std::string&) override;
};
struct PlayerConfig {
    uint64_t seed = 1;
    int moveTimeMs = 1000;
    uint64_t workLimit = 250000;
    int layoutCandidates = 48;
    bool deterministic = false;
    // False: accept the referee's START parameters as given (the 2013 platform lets
    // the organiser choose time 1000-3600 s and steps 10-31). Set strict-rules=1 to
    // demand the document's fixed 1800 s / 31 steps again.
    bool strictRules = false;
    std::string layoutPolicy = "random";
    // Final document/referee confirmation: shared quiet plies, mover loses.
    QuietPolicy quietPolicy = QuietPolicy::MoverLoses;
    QuietScope quietScope = QuietScope::Shared;
    std::vector<std::string> layoutLibrary;
};
using DecisionFunction = std::function<Move(const Observer&, const RulesConfig&,
                                          std::mt19937_64&, Budget&)>;
using FallbackFunction = std::function<Move(const Observer&, const RulesConfig&,
                                          std::mt19937_64&)>;
class ProtocolSession {
    const Clock& clock_;
    Logger& logger_;
    PlayerConfig config_;
    DecisionFunction decide_;
    FallbackFunction fallback_;
    std::mt19937_64 random_;
    Observer observer_;
    RulesConfig rules_;
    Move pending_;
    bool started_ = false, waitingResult_ = false, finished_ = false;
    bool firstGo_ = true, waitingEnd_ = false;
    int first_ = 0;
    int64_t usedMs_ = 0;
public:
    ProtocolSession(const Clock&, Logger&, const PlayerConfig&, DecisionFunction, FallbackFunction);
    // Empty output is normal for RESULT/END; no invented platform commands.
    std::string handle(const std::string& line);
    bool finished() const { return finished_; }
    bool waitingForEnd() const { return waitingEnd_; }
    const Observer& observation() const { return observer_; }
    int64_t usedMs() const { return usedMs_; }
    bool platformPrevalidationSupported() const { return false; }
};
}
