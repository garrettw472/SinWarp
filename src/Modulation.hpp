#pragma once

#include <algorithm>
#include <array>
#include <cmath>

namespace sinwarp {

class Lfo
{
public:
    static constexpr int controlFrames = 16;
    struct SyncDivision { const char* name; double cyclesPerBar; };
    // Keep the original six indices stable for saved patches and factory programs.
    inline static constexpr std::array<SyncDivision, 18> syncDivisions{{
        {"1 bar", 1}, {"1/2", 2}, {"1/4", 4}, {"1/8", 8}, {"1/16", 16}, {"1/32", 32},
        {"1 bar D", 2.0 / 3}, {"1/2 D", 4.0 / 3}, {"1/4 D", 8.0 / 3},
        {"1/8 D", 16.0 / 3}, {"1/16 D", 32.0 / 3}, {"1/32 D", 64.0 / 3},
        {"1 bar T", 1.5}, {"1/2 T", 3}, {"1/4 T", 6}, {"1/8 T", 12}, {"1/16 T", 24}, {"1/32 T", 48}
    }};

    void reset() { phase_ = 0; }

    float tick(int shape, float hertz, double sampleRate, bool unipolar)
    {
        float value;
        switch (shape)
        {
            case 1: value = static_cast<float>(1.0 - 4.0 * std::abs(phase_ - 0.5)); break;
            case 2: value = static_cast<float>(2.0 * phase_ - 1.0); break;
            case 3: value = phase_ < 0.5 ? 1.0f : -1.0f; break;
            default: value = static_cast<float>(std::sin(6.283185307179586 * phase_)); break;
        }
        phase_ += controlFrames * hertz / sampleRate;
        phase_ -= std::floor(phase_);
        return unipolar ? value * 0.5f + 0.5f : value;
    }

    static float syncRate(int division, double bpm)
    {
        const double tempo = std::isfinite(bpm) && bpm > 0 ? std::clamp(bpm, 20.0, 400.0) : 120.0;
        const auto& timing = syncDivisions[std::clamp(division, 0, static_cast<int>(syncDivisions.size()) - 1)];
        return static_cast<float>(tempo * timing.cyclesPerBar / 240.0);
    }

private:
    double phase_ = 0;
};

struct ModRoute
{
    int parameter = -1;
    float atZero = 0;
    float atOne = 0;

    float macroOffset(float value) const
    {
        return atZero + (atOne - atZero) * value;
    }
};

} // namespace sinwarp
