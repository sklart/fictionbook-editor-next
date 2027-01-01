#pragma once

#include <cstdint>

class ThumbReleaseState {
public:
    constexpr void Reset() { phase_ = Phase::Idle; }
    constexpr void Begin() { phase_ = Phase::Pressed; consumed_ = false; }

    constexpr void Track(int before, int after)
    {
        if (phase_ == Phase::Pressed && before != after) phase_ = Phase::Moved;
        if (phase_ == Phase::Moved) top_ = after;
    }

    constexpr void Commit()
    {
        if (phase_ == Phase::Moved) phase_ = Phase::Committed;
    }

    constexpr void End(std::uint64_t now, int top)
    {
        if (phase_ != Phase::Committed || consumed_) {
            Reset();
            return;
        }
        phase_ = Phase::AwaitingVisibility;
        top_ = top;
        releasedAt_ = now;
    }

    constexpr void FinishTracking()
    {
        if (phase_ != Phase::AwaitingVisibility) Reset();
    }

    constexpr bool ConsumeVisibility(std::uint64_t now, int top)
    {
        constexpr std::uint64_t kReleaseWindowMs = 750;
        if (phase_ == Phase::AwaitingVisibility) {
            Reset();
            return top_ == top && now - releasedAt_ <= kReleaseWindowMs;
        }
        if ((phase_ != Phase::Moved && phase_ != Phase::Committed) || consumed_ || top_ != top) {
            return false;
        }
        consumed_ = true;
        return true;
    }

private:
    enum class Phase { Idle, Pressed, Moved, Committed, AwaitingVisibility };
    Phase phase_ = Phase::Idle;
    bool consumed_ = false;
    int top_ = 0;
    std::uint64_t releasedAt_ = 0;
};
