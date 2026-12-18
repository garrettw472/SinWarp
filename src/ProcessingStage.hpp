#pragma once

#include <algorithm>
#include <array>
#include <cmath>

namespace sinwarp {

struct Stereo
{
    float left = 0;
    float right = 0;
};

inline float dbGain(float db) { return std::pow(10.0f, db * 0.05f); }
inline float mix(float dry, float wet, float amount) { return dry + (wet - dry) * amount; }
inline Stereo mix(Stereo dry, Stereo wet, float amount)
{
    return {mix(dry.left, wet.left, amount), mix(dry.right, wet.right, amount)};
}

inline float bounded(float sample)
{
    return std::isfinite(sample) ? std::clamp(sample, -16.0f, 16.0f) : 0;
}

struct PeakCompressor
{
    float gain = 1;
    float power = 0;

    static float coefficient(float ms, float rate)
    {
        return -std::expm1(-1000.0f / (ms * rate));
    }

    Stereo process(Stereo input, float threshold, float exponent,
                   float attack, float release, float makeup, int mode = 0, float knee = 0)
    {
        float peak = std::max(std::abs(input.left), std::abs(input.right));
        if (mode == 1)
        {
            power += attack * (peak * peak - power);
            peak = std::sqrt(std::max(power, 0.0f));
        }
        if (mode == 2) attack *= 0.25f;
        float target = peak > threshold && exponent > 0
            ? std::pow(threshold / peak, exponent) : 1.0f;
        if (knee > 0 && peak > 0 && exponent > 0)
        {
            const float over = 20.0f * std::log10(peak / threshold);
            if (std::abs(over) < 0.5f * knee)
            {
                const float distance = over + 0.5f * knee;
                target = dbGain(-exponent * distance * distance / (2.0f * knee));
            }
        }
        gain += (target < gain ? attack : release) * (target - gain);
        const float applied = gain * makeup;
        return {input.left * applied, input.right * applied};
    }
};

class OttCompressor
{
public:
    void prepare(float rate)
    {
        highCoef_ = -std::expm1(-6.2831853f * 2500 / rate);
        lowCoef_ = -std::expm1(-6.2831853f * 120 / rate);
        reset();
    }

    void reset() { bands_ = {}; high_ = {}; low_ = {}; tick_ = 0; }

    Stereo process(Stereo input, float threshold, float exponent, float attack, float release, float makeup, float knee)
    {
        const Stereo lowMid = crossover(input, high_, highCoef_);
        const Stereo bass = crossover(lowMid, low_, lowCoef_);
        const std::array<Stereo, 3> split{bass, {lowMid.left - bass.left, lowMid.right - bass.right},
            {input.left - lowMid.left, input.right - lowMid.right}};
        Stereo result{};
        for (int i = 0; i < 3; ++i) {
            auto& band = bands_[i];
            const float peak = std::max(std::abs(split[i].left), std::abs(split[i].right));
            band.peak = std::max(peak, band.peak * (1 - release));
            if (tick_ == 0) {
                const float upwardThreshold = threshold * .5f;
                constexpr float floor = .0001f;
                band.target = 1;
                if (exponent > 0 && band.peak > floor) {
                    const float level = 20.0f * std::log10(band.peak / threshold);
                    const float down = softOver(level, knee);
                    const float up = softOver(-6.0206f - level, knee);
                    const float boost = std::min(12.0f, exponent * up) *
                        std::min(1.0f, (band.peak - floor) / (3 * floor));
                    band.target = dbGain(boost - exponent * down);
                }
            }
            band.gain += (band.target - band.gain) * (band.target < band.gain ? attack : release);
            result.left += split[i].left * band.gain;
            result.right += split[i].right * band.gain;
        }
        tick_ = (tick_ + 1) % 16;
        return {result.left * makeup, result.right * makeup};
    }

private:
    static float softOver(float level, float knee)
    {
        if (knee <= 0 || std::abs(level) >= knee * .5f) return std::max(0.0f, level);
        const float distance = level + knee * .5f;
        return distance * distance / (2 * knee);
    }

    static Stereo crossover(Stereo input, std::array<Stereo, 2>& poles, float coefficient)
    {
        for (auto& pole : poles) {
            pole = mix(pole, input, coefficient);
            input = pole;
        }
        return input;
    }

    struct Band { float peak = 0, gain = 1, target = 1; };
    std::array<Band, 3> bands_{};
    std::array<Stereo, 2> high_{}, low_{};
    float highCoef_ = 0, lowCoef_ = 0;
    int tick_ = 0;
};

struct Saturator
{
    static float process(float sample, float drive, float level, int mode = 0, float character = 0.5f)
    {
        const float driven = sample * drive;
        const float shape = 0.5f + character;
        switch (mode)
        {
            case 1: {
                // Tube-style asymmetrical curvature, followed by stage DC rejection.
                const float x = driven * (driven >= 0 ? shape : 0.5f);
                return level * x / (1.0f + std::abs(x));
            }
            case 2: {
                // Tape-style broad, symmetric knee.
                const float x = driven * shape;
                return level * x / std::sqrt(1.0f + x * x);
            }
            case 3: {
                // Transistor-style cubic knee.
                const float x = std::clamp(driven * shape, -1.0f, 1.0f);
                return level * (1.5f * x - 0.5f * x * x * x);
            }
            case 4: return level * std::clamp(driven * shape, -1.0f, 1.0f);
            default: break;
        }
        // Odd rational tanh approximation with unity slope at the origin.
        const float x = std::clamp(sample * drive, -3.0f, 3.0f);
        const float squared = x * x;
        return level * x * (27.0f + squared) / (27.0f + 9.0f * squared);
    }
};

struct SoftClipper
{
    static float process(float sample, float drive, float ceiling, int mode = 0, float shape = 0.5f)
    {
        const float x = sample * drive;
        if (mode == 1) return std::clamp(x, -ceiling, ceiling);
        if (mode == 2) return std::clamp(x, -ceiling * (1.0f - 0.8f * shape), ceiling);
        if (mode == 3)
        {
            const float scaled = x * (1.0f + shape) / ceiling;
            const float phase = (scaled + 1.0f) * 0.25f;
            return ceiling * (1.0f - 4.0f * std::abs(phase - std::floor(phase) - 0.5f));
        }
        const float magnitude = std::abs(x);
        const float knee = 0.75f * ceiling;
        if (magnitude <= knee) return x;
        const float t = std::min((magnitude - knee) / (2.0f * (ceiling - knee)), 1.0f);
        return std::copysign(knee + (ceiling - knee) * t * (2.0f - t), x);
    }
};

struct Lowpass
{
    struct Coefficients
    {
        float a1, a2, a3, damping;

        static Coefficients make(float cutoff, float damping, float rate)
        {
            const float g = std::tan(3.141592653589793f * std::min(cutoff / rate, 0.45f));
            const float a1 = 1.0f / (1.0f + g * (g + damping));
            const float a2 = g * a1;
            return {a1, a2, g * a2, damping};
        }
    };

    float s1 = 0;
    float s2 = 0;

    float process(float x, Coefficients c, int mode = 0)
    {
        const float v3 = x - s2;
        const float v1 = c.a1 * s1 + c.a2 * v3;
        const float v2 = s2 + c.a2 * s1 + c.a3 * v3;
        s1 = cleanState(2.0f * v1 - s1);
        s2 = cleanState(2.0f * v2 - s2);
        const float high = x - c.damping * v1 - v2;
        switch (mode)
        {
            case 1: return bounded(high);
            case 2: return bounded(v1);
            case 3: return bounded(high + v2);
            default: return bounded(v2);
        }
    }

    static float cleanState(float x)
    {
        // Cut subnormal tails and recover from invalid state without affecting audible levels.
        return std::isfinite(x) && std::abs(x) > 1e-20f ? x : 0.0f;
    }
};

class ProcessingStage
{
public:
    enum Processor { Compressor, Saturation, Clipper, ToneFilter, ProcessorCount };
    using Order = std::array<Processor, ProcessorCount>;
    inline static constexpr auto orders = [] {
        std::array<Order, 24> result{};
        Order order{Compressor, Saturation, Clipper, ToneFilter};
        for (auto& entry : result) {
            entry = order;
            std::next_permutation(order.begin(), order.end());
        }
        return result;
    }();

    enum Control
    {
        Enabled, Input, Output, Wet, Comp, Threshold, Ratio, Attack, Release, Makeup,
        Sat, SatDrive, SatLevel, Clip, ClipCeiling, ClipDrive, Filter, Cutoff, Resonance, Count
    };

    enum Extra { CompMode, SatMode, ClipMode, FilterMode, Character, ClipShape, FilterSlope, CompWet, Knee, SatWet, ClipWet, FilterDrive, ExtraCount };
    using Extras = std::array<float, ExtraCount>;
    static constexpr Extras extraDefaults{0, 0, 0, 0, 50, 50, 0, 100, 0, 100, 100, 0};

    using Controls = std::array<float, Count>;
    static constexpr Controls defaults{
        0, 0, 0, 100, 1, -18, 4, 10, 100, 0, 1, 6, 0, 1, -3, 0, 1, 20000, 0
    };

    void prepare(float rate)
    {
        rate_ = std::isfinite(rate) && rate >= 8000 ? rate : 44100;
        smoothing_ = PeakCompressor::coefficient(5, rate_);
        dcCoefficient_ = -std::expm1(-62.831853f / rate_);
        switchStep_ = 1000.0f / (5.0f * rate_);
        ott_.prepare(rate_);
        reset();
    }

    void reset()
    {
        compressor_ = {};
        ott_.reset();
        clearExtensions();
        filters_ = {};
        active_ = false;
        currentOrder_ = targetOrder_;
        orderWet_ = 1;
        configured_ = false;
        lastCutoff_ = -1;
        current_ = target_ = {};
    }

    // Call at block boundaries. Convert user controls to DSP units only on change.
    void configure(const Controls& controls)
    {
        if (configured_ && controls == previous_) return;
        previous_ = controls;
        configured_ = true;
        target_ = controls;
        target_[Input] = dbGain(controls[Input]);
        target_[Output] = dbGain(controls[Output]);
        target_[Wet] = controls[Wet] * 0.01f;
        target_[Threshold] = dbGain(controls[Threshold]);
        target_[Ratio] = 1.0f - 1.0f / controls[Ratio];
        target_[Attack] = PeakCompressor::coefficient(controls[Attack], rate_);
        target_[Release] = PeakCompressor::coefficient(controls[Release], rate_);
        target_[Makeup] = dbGain(controls[Makeup]);
        target_[SatDrive] = dbGain(controls[SatDrive]);
        target_[SatLevel] = dbGain(controls[SatLevel]);
        target_[ClipCeiling] = dbGain(controls[ClipCeiling]);
        target_[ClipDrive] = dbGain(controls[ClipDrive]);
        target_[Resonance] = mix(1.41421356f, 0.25f, controls[Resonance] * 0.01f);
    }

    void configureExtras(const Extras& extras)
    {
        if (extras == lastExtras_) return;
        lastExtras_ = extras;
        extras_ = extras;
        extras_[FilterDrive] = dbGain(extras[FilterDrive]) - 1.0f;
    }

    bool needsProcessing() const { return isProcessing() || target_[Enabled] > 0; }
    bool isProcessing() const { return current_[Enabled] > 0; }
    void configureOrder(int order) { targetOrder_ = order; }

    Stereo process(Stereo input)
    {
        const Stereo dry{bounded(input.left), bounded(input.right)};
        if (current_[Enabled] == 0 && target_[Enabled] == 0) return dry;

        if (!active_)
        {
            currentOrder_ = targetOrder_;
            orderWet_ = 1;
            current_ = target_;
            current_[Enabled] = 0;
            compressor_ = {};
            ott_.reset();
            clearExtensions();
            filters_ = {};
            extended_ = extras_;
            active_ = true;
        }

        ramp(Enabled);
        if (current_[Enabled] == 0)
        {
            active_ = false;
            return dry;
        }
        for (int i = Input; i < Count; ++i)
        {
            if (i == Comp || i == Sat || i == Clip || i == Filter) ramp(i);
            else current_[i] += smoothing_ * (target_[i] - current_[i]);
        }

        for (int i : {Character, ClipShape, CompWet, Knee, SatWet, ClipWet, FilterDrive})
            extended_[i] += smoothing_ * (extras_[i] - extended_[i]);

        Stereo wet{bounded(dry.left * current_[Input]), bounded(dry.right * current_[Input])};
        if (currentOrder_ != targetOrder_)
        {
            orderWet_ = std::max(0.0f, orderWet_ - switchStep_);
            if (orderWet_ == 0)
            {
                currentOrder_ = targetOrder_;
                compressor_ = {};
                ott_.reset();
                filters_ = {};
                clearExtensions();
            }
        }
        else if (orderWet_ < 1)
            orderWet_ = std::min(1.0f, orderWet_ + switchStep_);

        const auto& order = orders[currentOrder_];
        for (int slot = 0; slot < ProcessorCount; ++slot)
        {
            const auto processor = order[slot];
            if (processor == Compressor) wet = compress(wet);
            else if (processor == ToneFilter) wet = filter(wet);
            else
            {
                const bool grouped = slot + 1 < ProcessorCount &&
                    (order[slot + 1] == Saturation || order[slot + 1] == Clipper);
                wet = distort(wet, processor, grouped);
                if (grouped) ++slot;
            }
        }
        wet = {bounded(wet.left * current_[Output]), bounded(wet.right * current_[Output])};
        return mix(dry, wet, current_[Enabled] * current_[Wet] * orderWet_);
    }

private:
    Stereo compress(Stereo wet)
    {
        const int mode = static_cast<int>(extras_[CompMode]);
        if (mode != previousCompMode_ || current_[Comp] <= 0) {
            compressor_ = {};
            ott_.reset();
            previousCompMode_ = mode;
        }
        if (current_[Comp] <= 0) return wet;
        const Stereo compressed = mode == 3
            ? ott_.process(wet, current_[Threshold], current_[Ratio], current_[Attack], current_[Release], current_[Makeup], extended_[Knee])
            : compressor_.process(wet, current_[Threshold], current_[Ratio], current_[Attack], current_[Release],
                current_[Makeup], mode, extended_[Knee]);
        return mix(wet, compressed, current_[Comp] * extended_[CompWet] * 0.01f);
    }

    Stereo distort(Stereo wet, Processor first, bool grouped)
    {
        auto& history = nonlinear_[first == Saturation || grouped ? 0 : 1];
        const bool sat = (first == Saturation || grouped) && current_[Sat] > 0;
        const bool clip = (first == Clipper || grouped) && current_[Clip] > 0;
        if (sat || clip)
        {
            const auto saturate = [&](Stereo input) {
                if (sat)
                {
                    const int mode = static_cast<int>(extras_[SatMode]);
                    const float character = extended_[Character] * 0.01f;
                    input = mix(input, {Saturator::process(input.left, current_[SatDrive], current_[SatLevel], mode, character),
                        Saturator::process(input.right, current_[SatDrive], current_[SatLevel], mode, character)}, current_[Sat] * extended_[SatWet] * 0.01f);
                }
                return input;
            };
            const auto limit = [&](Stereo input) {
                if (clip)
                {
                    const int mode = static_cast<int>(extras_[ClipMode]);
                    const float shape = extended_[ClipShape] * 0.01f;
                    input = mix(input, {SoftClipper::process(input.left, current_[ClipDrive], current_[ClipCeiling], mode, shape),
                        SoftClipper::process(input.right, current_[ClipDrive], current_[ClipCeiling], mode, shape)}, current_[Clip] * extended_[ClipWet] * 0.01f);
                }
                return input;
            };
            const auto nonlinear = [&](Stereo input) {
                return first == Saturation ? limit(saturate(input)) : saturate(limit(input));
            };
            const bool newSat = sat && extended_[SatWet] > 0 && extras_[SatMode] != 0;
            const bool newClip = clip && extended_[ClipWet] > 0 && extras_[ClipMode] != 0;
            if (newSat || newClip)
            {
                // Grouped 2x processing: interpolate the midpoint, then decimate with [1,2,1].
                if (!history.primed) history.input = wet;
                const auto midpoint = nonlinear(mix(history.input, wet, 0.5f));
                const auto endpoint = nonlinear(wet);
                if (!history.primed) history.endpoint = endpoint;
                history.input = wet;
                wet = mix(mix(history.endpoint, endpoint, 0.5f), midpoint, 0.5f);
                history.endpoint = endpoint;
                history.primed = true;
            }
            else
            {
                wet = nonlinear(wet);
                history.primed = false;
            }
            if ((newSat && extras_[SatMode] == 1) || (newClip && extras_[ClipMode] == 2))
            {
                auto& dc = history.dc;
                dc.left = Lowpass::cleanState(dc.left + dcCoefficient_ * (wet.left - dc.left));
                dc.right = Lowpass::cleanState(dc.right + dcCoefficient_ * (wet.right - dc.right));
                wet = {wet.left - dc.left, wet.right - dc.right};
            }
            else history.dc = {};
        }
        else history = {};
        return wet;
    }

    Stereo filter(Stereo wet)
    {
        if (current_[Filter] > 0)
        {
            if (current_[Cutoff] != lastCutoff_ || current_[Resonance] != lastDamping_)
            {
                lastCutoff_ = current_[Cutoff];
                lastDamping_ = current_[Resonance];
                coefficients_ = Lowpass::Coefficients::make(lastCutoff_, lastDamping_, rate_);
            }
            const int mode = static_cast<int>(extras_[FilterMode]);
            const auto drive = [&](float x) {
                const float amount = extended_[FilterDrive];
                return bounded(amount > 0 ? Saturator::process(x, 1.0f + amount, 1) : x);
            };
            Stereo filtered{filters_[0].process(drive(wet.left), coefficients_, mode),
                            filters_[1].process(drive(wet.right), coefficients_, mode)};
            if (extras_[FilterSlope] > 0)
                filtered = {secondFilters_[0].process(filtered.left, coefficients_, mode),
                            secondFilters_[1].process(filtered.right, coefficients_, mode)};
            else secondFilters_ = {};
            wet = mix(wet, filtered, current_[Filter]);
        }
        else { filters_ = {}; secondFilters_ = {}; }

        return wet;
    }

    void clearExtensions()
    {
        secondFilters_ = {};
        nonlinear_ = {};
    }

    void ramp(int index)
    {
        const float delta = target_[index] - current_[index];
        current_[index] += std::clamp(delta, -switchStep_, switchStep_);
    }

    float rate_ = 44100;
    float smoothing_ = PeakCompressor::coefficient(5, rate_);
    float switchStep_ = 1000.0f / (5.0f * rate_);
    bool active_ = false;
    bool configured_ = false;
    Controls previous_{}, current_{}, target_{};
    PeakCompressor compressor_{};
    OttCompressor ott_{};
    int previousCompMode_ = 0;
    std::array<Lowpass, 2> filters_{};
    std::array<Lowpass, 2> secondFilters_{};
    Extras lastExtras_ = extraDefaults, extras_ = extraDefaults, extended_ = extraDefaults;
    struct NonlinearHistory { Stereo input{}, endpoint{}, dc{}; bool primed = false; };
    std::array<NonlinearHistory, 2> nonlinear_{};
    int currentOrder_ = 0, targetOrder_ = 0;
    float orderWet_ = 1;
    float dcCoefficient_ = 0.00142f;
    Lowpass::Coefficients coefficients_{};
    float lastCutoff_ = -1;
    float lastDamping_ = -1;
};

} // namespace sinwarp
