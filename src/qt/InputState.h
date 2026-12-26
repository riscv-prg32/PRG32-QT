#pragma once
#include <algorithm>
#include <array>
#include <cstdint>

/** Buttons that act only when held on purpose: prg32_input_long_press() in the firmware's
 * prg32_input_common.c. */
class LongPress {
  public:
    /** Longest time between two reads of one hold; over a longer gap the buttons may have been released. */
    static constexpr std::int64_t MaximumGapMs = 1000;
    /**
     * Call on every read. `nowMs` is a clock that never goes back.
     * @return true once the buttons were down on every read for `holdMs`; the count then starts again.
     */
    bool update(bool down, std::int64_t nowMs, std::int64_t holdMs) {
        if (!down) {
            down_ = false;
            return false;
        }
        if (!down_ || nowMs - lastMs_ > MaximumGapMs) {
            down_ = true;
            sinceMs_ = nowMs;
        }
        lastMs_ = nowMs;
        if (nowMs - sinceMs_ < holdMs)
            return false;
        down_ = false;
        return true;
    }

  private:
    bool down_ = false;
    std::int64_t sinceMs_ = 0;
    std::int64_t lastMs_ = 0;
};

class InputState {
  public:
    enum Source : std::size_t {
        Ui = 0,
        Keyboard = 1,
        Controller0 = 2,
        Controller1 = 3,
        Remote = 4,
        SourceCount = 5
    };
    void set(Source source, std::uint32_t mask, bool down) {
        auto& v = masks_[source];
        if (down) {
            pendingPresses_ |= mask & ~v;
            v |= mask;
        } else {
            v &= ~mask;
        }
    }
    void replace(Source source, std::uint32_t mask) {
        pendingPresses_ |= mask & ~masks_[source];
        masks_[source] = mask;
    }
    std::uint32_t value(Source source) const {
        return masks_[source];
    }
    std::uint32_t merged() const {
        std::uint32_t v = 0;
        for (auto m : masks_)
            v |= m;
        return v;
    }
    std::uint32_t takeMerged() {
        std::uint32_t result = merged() | pendingPresses_;
        pendingPresses_ = 0;
        return result;
    }
    void clear(Source source) {
        pendingPresses_ &= ~masks_[source];
        masks_[source] = 0;
    }

  private:
    std::array<std::uint32_t, SourceCount> masks_{};
    std::uint32_t pendingPresses_ = 0;
};
