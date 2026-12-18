#pragma once

#include <algorithm>
#include <cmath>

namespace sinwarp {

class SineWarp
{
public:
    enum Mode { Off, Sync, FM, Bend, PWM, Fold };

    static constexpr double tau = 6.283185307179586;

    float process(double phase, double step, int mode, float depth, float ratio)
    {
        if (mode != FM) fmOffset_ = modPhase_ = 0;
        const auto sine = [](double p) { return static_cast<float>(std::sin(tau * p)); };
        if (mode == Off || depth <= 0) return sine(phase);

        // Back down harmonic depth as the fundamental approaches Nyquist.
        const float amount = depth * static_cast<float>(std::clamp((0.225 / step - 1.0) * 0.5, 0.0, 1.0));
        if (mode == FM)
        {
            const double modStep = std::min(step * ratio, 0.45);
            const float deviation = std::min(3.0f * amount, static_cast<float>(0.45 / step - 1.0));
            const float output = sine(phase + fmOffset_);
            // Integrate instantaneous frequency deviation using the exact integral
            // of a sine over one sample. At constant settings this also prevents drift.
            fmOffset_ += std::max(0.0f, deviation) * step *
                sine(modPhase_ + 0.5 * modStep) * (std::sin(0.5 * tau * modStep) / (0.5 * tau * modStep));
            fmOffset_ -= std::floor(fmOffset_ + 0.5);
            modPhase_ += modStep;
            modPhase_ -= std::floor(modPhase_);
            return output;
        }

        const auto waveform = [&](double p) {
            p -= std::floor(p);
            switch (mode)
            {
                case Sync: {
                    // Window each reset so value and slope match across the period.
                    const float window = sine(0.5 * p);
                    return sine(p) * (1.0f - amount) +
                        amount * window * window * sine(p * (1.0 + 5.0 * amount));
                }
                case Bend:
                    return sine(p + (0.8 * amount / tau) * sine(p));
                case PWM: {
                    const double width = 0.5 - 0.4 * amount;
                    return sine(p < width ? 0.5 * p / width : 0.5 + 0.5 * (p - width) / (1.0 - width));
                }
                case Fold: {
                    const float x = sine(p);
                    const float triangle = (x * (1.0f + 5.0f * amount) + 1.0f) * 0.25f;
                    return 1.0f - 4.0f * std::abs(triangle - std::floor(triangle) - 0.5f);
                }
                default: return sine(p);
            }
        };

        if (amount <= 0) return sine(phase);
        // A centered 2x low-pass for the sharper shapes. No lookahead buffer is needed
        // because phase is known analytically on both sides of the current sample.
        if (mode == Sync || mode == PWM || mode == Fold)
        {
            const float filtered = 0.5f * waveform(phase) +
                0.25f * (waveform(phase - step * 0.5) + waveform(phase + step * 0.5));
            const float blend = std::min(1.0f, amount * 16.0f);
            return sine(phase) + blend * (filtered - sine(phase));
        }
        return waveform(phase);
    }

private:
    double fmOffset_ = 0;
    double modPhase_ = 0;
};

} // namespace sinwarp
