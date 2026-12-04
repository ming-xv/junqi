#pragma once
#include <chrono>
#include <cstdint>
#include <limits>

namespace jq {
class Clock {
public:
    virtual ~Clock() = default;
    virtual int64_t nowMs() const = 0;
};
class SteadyClock final : public Clock {
public:
    int64_t nowMs() const override {
        return std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count();
    }
};
class ManualClock final : public Clock {
public:
    int64_t value = 0;
    int64_t nowMs() const override { return value; }
    void advance(int64_t ms) { value += ms; }
};
struct DeadlineExceeded {};
enum class BudgetStop { None, Work, Time };
class Budget {
    const Clock& clock_;
    int64_t deadline_;
    uint64_t limit_, work_ = 0;
    mutable BudgetStop stop_ = BudgetStop::None;
public:
    Budget(const Clock& clock, int64_t deadlineMs,
           uint64_t maxWork = std::numeric_limits<uint64_t>::max())
        : clock_(clock), deadline_(deadlineMs), limit_(maxWork) {}
    bool expired() const {
        if (work_ >= limit_) { stop_ = BudgetStop::Work; return true; }
        if (clock_.nowMs() >= deadline_) { stop_ = BudgetStop::Time; return true; }
        return false;
    }
    bool consume(uint64_t amount = 1) {
        if (expired()) return false;
        if (amount > limit_ - work_) { stop_ = BudgetStop::Work; return false; }
        work_ += amount;
        return true;
    }
    void check() const { if (expired()) throw DeadlineExceeded{}; }
    uint64_t work() const { return work_; }
    // Read the cause already observed by the guard; no extra clock read after
    // a deadline (or synthetic clock exception) is needed for diagnostics.
    BudgetStop stopReason() const { return stop_; }
    int64_t remainingMs() const { return clock_.nowMs() >= deadline_ ? 0 : deadline_ - clock_.nowMs(); }
};
}
