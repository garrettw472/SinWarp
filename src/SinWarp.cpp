#include "mpc_plugin.h"
#include "dsp/adsr.h"
#include "ProcessingStage.hpp"
#include "SineWarp.hpp"
#include "Modulation.hpp"
#include "BassBank.hpp"

#include <array>
#include <cmath>
#include <cstdint>
#include <stdexcept>
#include <string_view>

class SinWarp : public mpc::Plugin
{
public:
    SinWarp() : Plugin(makeInfo())
    {
        addParam(mpc::floatParam("sw_volume", "Volume", -60, 0, -6, "dB", 1));
        addParam(mpc::logParam("sw_attack", "Attack", 2, 5000, 5, "ms", 0));
        addParam(mpc::logParam("sw_decay", "Decay", 2, 5000, 150, "ms", 0));
        addParam(mpc::floatParam("sw_sustain", "Sustain", 0, 100, 80, "%", 0));
        addParam(mpc::logParam("sw_release", "Release", 5, 5000, 200, "ms", 0));

        for (int stage = 0; stage < StageCount; ++stage) addStageParameters(stage);
        for (int stage = 0; stage < StageCount; ++stage) addStageExtras(stage);
        addParam(mpc::choiceParam("sw_warp", "Warp Mode", {"Off", "Sync", "FM", "Bend", "PWM", "Fold"}, 0));
        addParam(mpc::floatParam("sw_warp_amt", "Warp Amt", 0, 100, 0, "%", 0));
        addParam(mpc::logParam("sw_fm_ratio", "FM Ratio", 0.25f, 8, 2, "x", 2));
        addParam(mpc::floatParam("sw_master_mix", "Master Mix", 0, 100, 100, "%", 0));
        for (int stage = 0; stage < StageCount; ++stage)
        {
            const auto number = std::to_string(stage + 1);
            addParam(mpc::choiceParam(("sw_s" + number + "_comp_preset").c_str(),
                ("C" + number + " Strength").c_str(), {"Custom", "Light", "Medium", "Heavy"}, 0));
        }
        addModulationParameters();
        for (int i = 0; i < LfoCount; ++i)
        {
            const auto id = "sw_lfo" + std::to_string(i + 1) + "_rate_qlink";
            const auto name = "LFO " + std::to_string(i + 1) + " Rate Q-Link";
            addParam(mpc::floatParam(id.c_str(), name.c_str(), 0, 1, 0, "", 3));
        }
        addAdditionalLfo(4, param(LfoTarget).choices);
        auto octave = mpc::boolParam("sw_bass_octave", "Bass Octave", true);
        octave.automatable = false;
        addParam(octave);
        addParam(mpc::floatParam("sw_amp_attack_shape", "Attack Shape", -100, 100, 0, "%", 0));
        for (int i = 1; i <= EnvelopeCount; ++i) {
            const auto id = "sw_env" + std::to_string(i) + "_attack_shape";
            const auto name = "Env " + std::to_string(i) + " Attack Shape";
            addParam(mpc::floatParam(id.c_str(), name.c_str(), -100, 100, 0, "%", 0));
        }
        for (int stage = 0; stage < StageCount; ++stage)
        {
            const auto prefix = "sw_s" + std::to_string(stage + 1) + "_";
            auto order = mpc::intParam((prefix + "chain").c_str(), "Processor Chain", 0,
                static_cast<int>(Stage::orders.size()) - 1, 6);
            order.automatable = false;
            addParam(order);
            for (int processor = 0; processor < Stage::ProcessorCount; ++processor)
                addParam(mpc::choiceParam((prefix + orderIds[processor]).c_str(), orderNames[processor],
                    {"1", "2", "3", "4"}, processor == Stage::Compressor ? 1 : processor == Stage::Saturation ? 0 : processor));
        }
        for (int stage = 0; stage < StageCount; ++stage)
            for (int slot = 0; slot < Stage::ProcessorCount; ++slot) {
                const auto id = "sw_s" + std::to_string(stage + 1) + "_slot" + std::to_string(slot + 1) + "_qlink";
                const auto name = "Stage " + std::to_string(stage + 1) + " Slot " + std::to_string(slot + 1);
                addParam(mpc::floatParam(id.c_str(), name.c_str(), 0, 1, 0));
            }
        for (int stage = 0; stage < StageCount; ++stage) {
            const auto id = "sw_s" + std::to_string(stage + 1) + "_order_preset";
            const auto name = "Stage " + std::to_string(stage + 1) + " Order Preset";
            addParam(mpc::choiceParam(id.c_str(), name.c_str(), {"Custom", "1", "2", "3", "4"}, 1));
        }
        addParam(mpc::boolParam("sw_sub_thru", "Sub Thru", false));
        addParam(mpc::floatParam("sw_sub_volume", "Sub Volume", -60, 12, -6, "dB", 1));
        std::vector<float> pureSine;
        pureSine.reserve(numParams());
        for (int i = 0; i < numParams(); ++i) pureSine.push_back(param(i).def);
        addProgram("Pure Sine", pureSine);
        for (const auto& patch : sinwarp::bassBank) {
            auto values = pureSine;
            for (size_t i = 0; i < std::size(sinwarp::bankParameters); ++i)
                values[sinwarp::bankParameters[i]] = patch.values[i];
            addProgram(patch.name, std::move(values));
        }
    }

public:
    void prepare(double sampleRate, int) override
    {
        rate_ = std::isfinite(sampleRate) && sampleRate >= 8000 ? sampleRate : 44100.0;
        smoothing_ = static_cast<float>(-std::expm1(-1.0 / (0.005 * rate_)));
        for (auto& stage : stages_) stage.prepare(static_cast<float>(rate_));
        reset();
    }

    void reset() override
    {
        for (auto& stage : stages_) stage.reset();
        voices_ = {};
        for (auto& voice : voices_)
            voice.envelope.setSampleRate(rate_);
        order_ = 0;
        for (auto& lfo : lfos_) lfo.reset();
        for (auto& env : modEnvelopes_) {
            env.reset();
            env.setSampleRate(rate_ / sinwarp::Lfo::controlFrames);
        }
        framesUntilLfoTick_ = 0;
        sourceValues_ = {};
        noteVelocity_ = modWheel_ = 0;
        velocityAtTick_ = wheelAtTick_ = 0;
        macroValue_ = parameter(Dirt, 0) * 0.01f;
        gain_ = volume();
        subGain_ = subGain();
        sustain_ = parameter(Sustain, 80) * 0.01f;
        warpDepth_ = parameter(WarpAmount, 0) * 0.01f;
        fmRatio_ = parameter(FmRatio, 2);
        masterMix_ = parameter(MasterMix, 100) * 0.01f;
    }

    void process(mpc::ProcessContext& ctx) override
    {
        const float baseAttack = parameter(Attack, 5);
        const float baseDecay = parameter(Decay, 150);
        const float baseRelease = parameter(Release, 200);
        const float baseSustain = parameter(Sustain, 80) * 0.01f;
        const float baseGain = volume();
        const float targetSub = subGain();
        const int warp = static_cast<int>(parameter(WarpMode, 0));
        const float baseDepth = parameter(WarpAmount, 0) * 0.01f;
        const float baseRatio = parameter(FmRatio, 2);
        const Modulation settings = readModulation(ctx.transport);
        const float baseMix = parameter(MasterMix, 100) * 0.01f;
        std::array<Stage*, StageCount> activeStages{};
        int activeCount = 0;
        std::array<Stage::Controls, StageCount> baseControls{};
        std::array<Stage::Extras, StageCount> baseExtras{};
        for (int stage = 0; stage < StageCount; ++stage)
        {
            stages_[stage].configureOrder(getInt(chainParameter(stage)));
            for (int i = 0; i < Stage::Count; ++i)
                baseControls[stage][i] = parameter(stageParameter(stage, i), Stage::defaults[i]);
            for (int i = 0; i < Stage::ExtraCount; ++i)
                baseExtras[stage][i] = parameter(extraParameter(stage, i), Stage::extraDefaults[i]);
        }
        for (int i = 0; i < EnvelopeCount; ++i)
        {
            const auto& env = settings.env[i];
            modEnvelopes_[i].set(env.attack, env.decay, env.sustain, env.release, parameter(EnvAttackShape + i, 0));
        }

        float targetGain = baseGain, targetDepth = baseDepth, targetRatio = baseRatio;
        float targetSustain = baseSustain, targetMix = baseMix;
        const float ampAttackShape = parameter(AmpAttackShape, 0);
        const auto applyModulation = [&](bool tick) {
            if (tick) advanceModulation(settings);
            const auto value = [&](int index, float fallback) {
                return settings.touches(index) ? modulated(index, settings) : fallback;
            };
            targetGain = settings.touches(Volume) ? sinwarp::dbGain(modulated(Volume, settings)) : baseGain;
            targetDepth = settings.touches(WarpAmount) ? modulated(WarpAmount, settings) * 0.01f : baseDepth;
            targetRatio = value(FmRatio, baseRatio);
            targetSustain = settings.touches(Sustain) ? modulated(Sustain, settings) * 0.01f : baseSustain;
            targetMix = settings.touches(MasterMix) ? modulated(MasterMix, settings) * 0.01f : baseMix;
            const float attack = value(Attack, baseAttack);
            const float decay = value(Decay, baseDecay);
            const float release = value(Release, baseRelease);
            if (!tick || settings.touches(Attack) || settings.touches(Decay) ||
                settings.touches(Sustain) || settings.touches(Release))
                for (auto& voice : voices_)
                    voice.envelope.set(attack, decay, targetSustain, release, ampAttackShape);
            for (int stage = 0; stage < StageCount; ++stage)
            {
                auto controls = baseControls[stage];
                auto extras = baseExtras[stage];
                bool changed = false;
                for (int i = 0; i < Stage::Count; ++i)
                {
                    const int index = stageParameter(stage, i);
                    if (settings.touches(index))
                    {
                        controls[i] = modulated(index, settings);
                        changed = true;
                    }
                }
                if (!tick || changed) stages_[stage].configure(controls);
                changed = false;
                for (int i = 0; i < Stage::ExtraCount; ++i)
                {
                    const int index = extraParameter(stage, i);
                    if (settings.touches(index))
                    {
                        extras[i] = modulated(index, settings);
                        changed = true;
                    }
                }
                if (!tick || changed) stages_[stage].configureExtras(extras);
            }
        };
        applyModulation(false);
        for (auto& stage : stages_)
            if (stage.needsProcessing()) activeStages[activeCount++] = &stage;
        int next = 0;
        for (int frame = 0; frame < ctx.numFrames; ++frame)
        {
            while (next < ctx.numMidiEvents && ctx.midi[next].sampleOffset <= frame)
                midi(ctx.midi[next++]);

            gain_ += smoothing_ * (targetGain - gain_);
            if (settings.active && framesUntilLfoTick_ == 0)
            {
                applyModulation(true);
                framesUntilLfoTick_ = sinwarp::Lfo::controlFrames;
            }
            if (framesUntilLfoTick_ > 0) --framesUntilLfoTick_;
            warpDepth_ += smoothing_ * (targetDepth - warpDepth_);
            fmRatio_ += smoothing_ * (targetRatio - fmRatio_);
            sustain_ += smoothing_ * (targetSustain - sustain_);
            const float mixDelta = targetMix - masterMix_;
            masterMix_ += std::abs(mixDelta) < 1e-5f ? mixDelta : smoothing_ * mixDelta;
            float sum = 0;
            float cleanSum = 0;
            for (auto& voice : voices_)
            {
                float current = 0;
                float clean = 0;
                if (voice.envelope.isActive())
                {
                    const float level = voice.envelope.process();
                    const float amplitude = voice.envelope.stage() == mpc::dsp::ADSR::Stage::Sustain
                        ? sustain_ : level;
                    current = voice.warp.process(voice.phase, voice.step, warp, warpDepth_, fmRatio_) * amplitude * voice.velocity;
                    clean = warp == sinwarp::SineWarp::Off || warpDepth_ <= 0 ? current :
                        static_cast<float>(std::sin(sinwarp::SineWarp::tau * voice.phase)) * amplitude * voice.velocity;
                    advance(voice.phase, voice.step);
                }

                // At a steal, fade out the previous contribution over 3 ms.
                // Repeated steals restart from the actual last rendered sample.
                if (voice.fade > 0)
                {
                    current += voice.fadeStart * voice.fade;
                    clean += voice.cleanFadeStart * voice.fade;
                    voice.fade = std::fmax(0, voice.fade - static_cast<float>(1.0 / (0.003 * rate_)));
                }
                voice.last = current;
                sum += current;
                voice.cleanLast = clean;
                cleanSum += clean;
            }

            const float dry = sum * 0.1f;
            sinwarp::Stereo wet{dry, dry};
            bool stageActive = false;
            for (int stage = 0; stage < activeCount; ++stage)
            {
                auto& processor = *activeStages[stage];
                wet = processor.process(wet);
                stageActive |= processor.isProcessing();
            }

            // Preserve the v0.1.0 arithmetic when every stage is bypassed.
            float left = stageActive ? wet.left * gain_ : sum * gain_ * 0.1f;
            float right = stageActive ? wet.right * gain_ : left;
            if (masterMix_ < 1)
            {
                const float clean = cleanSum * gain_ * 0.1f;
                left = sinwarp::mix(clean, left, masterMix_);
                right = sinwarp::mix(clean, right, masterMix_);
            }
            // Sum the phase-aligned clean fundamental after the wet/dry blend.
            const float delta = targetSub - subGain_;
            subGain_ += std::abs(delta) < 1e-6f ? delta : smoothing_ * delta;
            const float sub = cleanSum * gain_ * 0.1f * subGain_;
            left += sub;
            right += sub;
            if (ctx.numOutputs > 0 && ctx.outputs[0])
                ctx.outputs[0][frame] = mpc::clamp(left, -1.0f, 1.0f);
            if (ctx.numOutputs > 1 && ctx.outputs[1])
                ctx.outputs[1][frame] = mpc::clamp(right, -1.0f, 1.0f);
        }
    }

    float hostParameterValue(int index) const override
    {
        if (isMainSlot(index)) return getNormalised(mainSlotParameter(index));
        if (index >= LfoRateLink && index < LfoRateLink + LfoCount)
            return getNormalised(activeLfoRate(index - LfoRateLink));
        return getNormalised(index);
    }

    bool formatValue(int index, float, std::string& out) override
    {
        if (isMainSlot(index)) {
            const int target = mainSlotParameter(index);
            out = param(target).display(get(target));
            return true;
        }
        if (index < LfoRateLink || index >= LfoRateLink + LfoCount) return false;
        const int active = activeLfoRate(index - LfoRateLink);
        out = param(active).display(get(active));
        return true;
    }

    void parameterChanged(int index, float value) override
    {
        if (isMainSlot(index)) {
            const int target = mainSlotParameter(index);
            setNormalised(target, value);
            notifyHostParameterChanged(target);
            requestDisplayUpdate();
            return;
        }
        if (index >= StageOrderStart && index < StageOrderStart + StageCount * OrderStride)
        {
            const int stage = (index - StageOrderStart) / OrderStride;
            const int processor = index - chainParameter(stage) - 1;
            auto order = Stage::orders[getInt(chainParameter(stage))];
            if (processor >= 0) {
                const auto current = std::find(order.begin(), order.end(), static_cast<Stage::Processor>(processor));
                std::iter_swap(current, order.begin() + static_cast<int>(value));
                set(chainParameter(stage), orderIndex(order), false);
            }
            syncOrderPositions(stage, order, true);
            syncOrderPreset(stage, order, true);
            requestDisplayUpdate();
            return;
        }
        if (index >= OrderPresetStart && index < OrderPresetStart + StageCount)
        {
            const int stage = index - OrderPresetStart;
            const int preset = static_cast<int>(value);
            if (preset >= 1 && preset <= 4) {
                const auto& order = orderPresets[preset - 1];
                set(chainParameter(stage), orderIndex(order), false);
                notifyHostParameterChanged(chainParameter(stage));
                syncOrderPositions(stage, order, true);
            }
            requestDisplayUpdate();
            return;
        }
        if (index >= LfoRateLink && index < LfoRateLink + LfoCount)
        {
            setNormalised(activeLfoRate(index - LfoRateLink), value, false);
            requestDisplayUpdate();
            return;
        }
        for (int lfo = 0; lfo < LfoCount; ++lfo)
            if (index == lfoParameterStart(lfo) + 2)
            {
                requestDisplayUpdate();
                return;
            }
        if (index >= CompPresetStart && index < CompPresetStart + StageCount)
        {
            if (value < 1) return;
            const int stage = index - CompPresetStart;
            struct Preset { float threshold, ratio, attack, release, makeup, knee; };
            static constexpr Preset presets[] = {
                {-14, 2, 25, 120, 1, 6},
                {-22, 4, 12, 100, 3, 6},
                {-30, 8, 4, 85, 6, 4}
            };
            const auto& preset = presets[std::clamp(static_cast<int>(value), 1, 3) - 1];
            set(stageParameter(stage, Stage::Threshold), preset.threshold, false);
            set(stageParameter(stage, Stage::Ratio), preset.ratio, false);
            set(stageParameter(stage, Stage::Attack), preset.attack, false);
            set(stageParameter(stage, Stage::Release), preset.release, false);
            set(stageParameter(stage, Stage::Makeup), preset.makeup, false);
            set(extraParameter(stage, Stage::CompMode), 0, false);
            set(extraParameter(stage, Stage::CompWet), 100, false);
            set(extraParameter(stage, Stage::Knee), preset.knee, false);
            requestDisplayUpdate();
            return;
        }

        for (int stage = 0; stage < StageCount; ++stage)
        {
            const int base = stageParameter(stage, 0);
            const int extra = extraParameter(stage, 0);
            if ((index >= base + Stage::Threshold && index <= base + Stage::Makeup) ||
                index == extra + Stage::CompMode || index == extra + Stage::CompWet ||
                index == extra + Stage::Knee)
            {
                if (get(CompPresetStart + stage) != 0)
                {
                    set(CompPresetStart + stage, 0, false);
                    requestDisplayUpdate();
                }
                return;
            }
        }
    }

    void saveExtraState(std::vector<uint8_t>& out) override { out.push_back(13); }

    void loadExtraState(const uint8_t* data, size_t size) override
    {
        if (size == 0 || data[0] < 13) {
            set(SubThru, 0, false);
            set(SubVolume, -6, false);
        }
        if (size == 0 || data[0] < 4)
        {
            set(MasterMix, 100, false);
            for (int i = 0; i < StageCount; ++i) set(CompPresetStart + i, 0, false);
        }
        if (size == 0 || data[0] < 5)
            for (int i = 0; i < ModulationCount; ++i)
                set(LfoShape + i, modulationDefaults[i], false);
        if (size == 0 || data[0] < 6)
            for (int i = 0; i < ExtraModulationCount; ++i)
                set(ModulationEnd + i, extraModulationDefaults[i], false);
        if (size == 0 || data[0] < 7)
            for (int i = VelocityTarget; i <= WheelDepth; ++i) set(i, 0, false);
        if (size == 0 || data[0] < 8)
            for (int i = 0; i < LfoStride; ++i) set(Lfo4Start + i, lfo4Defaults[i], false);
        if (size == 0 || data[0] < 9) set(BassOctave, 0, false);
        if (size == 0 || data[0] < 10)
            for (int i = AmpAttackShape; i <= EnvAttackShape + EnvelopeCount - 1; ++i)
                set(i, mpc::dsp::ADSR::legacyAttackShape, false);
        else if (data[0] < 12)
            for (int i = AmpAttackShape; i <= EnvAttackShape + EnvelopeCount - 1; ++i)
                set(i, get(i) * 2 - 100, false);
        for (int stage = 0; stage < StageCount; ++stage) {
            const int index = chainParameter(stage);
            if (size == 0 || data[0] < 11) set(index, 0, false);
            syncOrderPositions(stage, Stage::orders[getInt(index)], false);
            syncOrderPreset(stage, Stage::orders[getInt(index)], false);
            if (size > 0 && data[0] >= 3 && data[0] < 12 && getInt(extraParameter(stage, Stage::CompMode)) == 3) {
                set(extraParameter(stage, Stage::CompMode), 0, false);
                set(stageParameter(stage, Stage::Ratio), 20, false);
            }
        }
        // Earlier chunks have no extra byte (v0.1) or contain only Stage 1 (v0.2).
        const int savedStages = size == 0 ? 0 : (data[0] == 1 ? 1 : StageCount);
        for (int stage = savedStages; stage < StageCount; ++stage)
            for (int i = 0; i < Stage::Count; ++i)
                set(stageParameter(stage, i), Stage::defaults[i]);
        if (size == 0 || data[0] < 3)
        {
            for (int stage = 0; stage < StageCount; ++stage)
                for (int i = 0; i < Stage::ExtraCount; ++i)
                    set(extraParameter(stage, i), Stage::extraDefaults[i]);
            set(WarpMode, 0);
            set(WarpAmount, 0);
            set(FmRatio, 2);
        }
    }

private:
    using Stage = sinwarp::ProcessingStage;
    enum { Volume, Attack, Decay, Sustain, Release, StageStart };
    static constexpr int StageCount = 4;
    static constexpr int ExtraStart = StageStart + StageCount * Stage::Count;
    enum { WarpMode = ExtraStart + StageCount * Stage::ExtraCount, WarpAmount, FmRatio, MasterMix, CompPresetStart };
    enum {
        LfoShape = CompPresetStart + StageCount, LfoRate, LfoSync, LfoDivision,
        LfoPolarity, LfoTarget, LfoDepth, Dirt, DirtTargetA, DirtMinA, DirtMaxA,
        DirtTargetB, DirtMinB, DirtMaxB, ModulationEnd
    };
    static constexpr int ModulationCount = ModulationEnd - LfoShape;
    static constexpr std::array<float, ModulationCount> modulationDefaults{
        0, 1, 0, 2, 0, 0, 100, 0, 0, 0, 0, 0, 0, 0
    };
    static constexpr int LfoCount = 4, OriginalLfoCount = 3, EnvelopeCount = 2, LfoStride = 7, EnvStride = 6;
    static constexpr int EnvStart = ModulationEnd + (OriginalLfoCount - 1) * LfoStride;
    static constexpr int ExtraModulationCount = (OriginalLfoCount - 1) * LfoStride + EnvelopeCount * EnvStride;
    enum { VelocityTarget = ModulationEnd + ExtraModulationCount, VelocityDepth, WheelTarget, WheelDepth, LfoRateLink };
    static constexpr int Lfo4Start = LfoRateLink + LfoCount;
    static constexpr int BassOctave = Lfo4Start + LfoStride;
    static constexpr int AmpAttackShape = BassOctave + 1, EnvAttackShape = AmpAttackShape + 1;
    static constexpr int StageOrderStart = EnvAttackShape + EnvelopeCount;
    static constexpr int OrderStride = Stage::ProcessorCount + 1;
    static constexpr int MainSlotStart = StageOrderStart + StageCount * OrderStride;
    static constexpr int OrderPresetStart = MainSlotStart + StageCount * Stage::ProcessorCount;
    static constexpr int SubThru = OrderPresetStart + StageCount;
    static constexpr int SubVolume = SubThru + 1;
    inline static constexpr std::array<Stage::Order, 4> orderPresets{{
        {Stage::Saturation, Stage::Compressor, Stage::Clipper, Stage::ToneFilter},
        {Stage::Saturation, Stage::Compressor, Stage::ToneFilter, Stage::Clipper},
        {Stage::Compressor, Stage::ToneFilter, Stage::Saturation, Stage::Clipper},
        {Stage::Compressor, Stage::Saturation, Stage::ToneFilter, Stage::Clipper}
    }};
    static constexpr const char* orderIds[] = {"comp_position", "sat_position", "clip_position", "filter_position"};
    static constexpr const char* orderNames[] = {"Compressor Position", "Saturation Position", "Clipper Position", "Filter Position"};

    static int chainParameter(int stage) { return StageOrderStart + stage * OrderStride; }
    static bool isMainSlot(int index)
    {
        return index >= MainSlotStart && index < MainSlotStart + StageCount * Stage::ProcessorCount;
    }
    int mainSlotParameter(int index) const
    {
        const int stage = (index - MainSlotStart) / Stage::ProcessorCount;
        const int slot = (index - MainSlotStart) % Stage::ProcessorCount;
        switch (Stage::orders[getInt(chainParameter(stage))][slot]) {
            case Stage::Compressor: return CompPresetStart + stage;
            case Stage::Saturation: return stageParameter(stage, Stage::SatDrive);
            case Stage::Clipper: return stageParameter(stage, Stage::ClipCeiling);
            default: return stageParameter(stage, Stage::Cutoff);
        }
    }
    static int orderIndex(const Stage::Order& order)
    {
        return static_cast<int>(std::find(Stage::orders.begin(), Stage::orders.end(), order) - Stage::orders.begin());
    }
    static void setPresetOrder(std::vector<float>& values, int stage, const Stage::Order& order)
    {
        const int index = chainParameter(stage);
        values[index] = static_cast<float>(orderIndex(order));
        for (int slot = 0; slot < Stage::ProcessorCount; ++slot)
            values[index + 1 + order[slot]] = static_cast<float>(slot);
        const auto match = std::find(orderPresets.begin(), orderPresets.end(), order);
        values[OrderPresetStart + stage] = match == orderPresets.end() ? 0.0f : float(match - orderPresets.begin() + 1);
    }
    void syncOrderPreset(int stage, const Stage::Order& order, bool notify)
    {
        const auto match = std::find(orderPresets.begin(), orderPresets.end(), order);
        const int preset = match == orderPresets.end() ? 0 : int(match - orderPresets.begin() + 1);
        const int index = OrderPresetStart + stage;
        if (getInt(index) == preset) return;
        set(index, float(preset), false);
        if (notify) notifyHostParameterChanged(index);
    }
    void syncOrderPositions(int stage, const Stage::Order& order, bool notify)
    {
        for (int slot = 0; slot < Stage::ProcessorCount; ++slot) {
            const int index = chainParameter(stage) + 1 + order[slot];
            if (getInt(index) == slot) continue;
            set(index, static_cast<float>(slot), false);
            if (notify) notifyHostParameterChanged(index);
        }
    }
    static constexpr std::array<float, LfoStride> lfo4Defaults{0, 1, 0, 2, 0, 0, 100};

    static int lfoParameterStart(int lfo)
    {
        if (lfo == 3) return Lfo4Start;
        return lfo == 0 ? LfoShape : ModulationEnd + (lfo - 1) * LfoStride;
    }

    int activeLfoRate(int lfo) const
    {
        const int start = lfoParameterStart(lfo);
        return start + (getBool(start + 2) ? 3 : 1);
    }

    static constexpr std::array<float, ExtraModulationCount> extraModulationDefaults{
        0, 1, 0, 2, 0, 0, 100,  0, 1, 0, 2, 0, 0, 100,
        10, 150, 30, 200, 0, 0,  10, 150, 30, 200, 0, 0
    };
    static constexpr std::array<int, 5> legacyDestinations{
        Stage::Threshold, Stage::SatDrive, Stage::ClipDrive, Stage::Cutoff, Stage::Resonance
    };

    struct Target { int index; std::string label; };

    static std::vector<Target> modulationTargets()
    {
        std::vector<Target> targets{{-1, "Off"}, {WarpAmount, "Warp Amount"}};
        const auto addStages = [&](auto fields, auto names, bool extra) {
            for (int stage = 0; stage < StageCount; ++stage)
                for (size_t i = 0; i < fields.size(); ++i)
                    targets.push_back({extra ? extraParameter(stage, fields[i]) : stageParameter(stage, fields[i]),
                                       "S" + std::to_string(stage + 1) + " " + names[i]});
        };
        addStages(legacyDestinations, std::array{"Threshold", "Sat Drive", "Clip Drive", "Cutoff", "Resonance"}, false);
        for (auto target : {Target{Volume, "Volume"}, Target{MasterMix, "Master Mix"}, Target{FmRatio, "FM Ratio"},
                           Target{Attack, "Voice Attack"}, Target{Decay, "Voice Decay"},
                           Target{Sustain, "Voice Sustain"}, Target{Release, "Voice Release"}})
            targets.push_back(std::move(target));
        addStages(std::array{Stage::Input, Stage::Output, Stage::Wet, Stage::Ratio, Stage::Attack,
                            Stage::Release, Stage::Makeup, Stage::SatLevel, Stage::ClipCeiling},
                  std::array{"Input Gain", "Output Gain", "Stage Mix", "Comp Ratio", "Comp Attack",
                             "Comp Release", "Makeup Gain", "Sat Level", "Clip Ceiling"}, false);
        addStages(std::array{Stage::Character, Stage::ClipShape, Stage::CompWet, Stage::Knee,
                            Stage::SatWet, Stage::ClipWet, Stage::FilterDrive},
                  std::array{"Sat Character", "Clip Shape", "Comp Mix", "Comp Knee",
                             "Sat Mix", "Clip Mix", "Filter Drive"}, true);
        return targets;
    }

    int targetParameter(int choice) const
    {
        return choice >= 0 && static_cast<size_t>(choice) < targets_.size() ? targets_[choice].index : -1;
    }

    int cutoffTarget(int stage) const
    {
        return modulationTarget(stageParameter(stage, Stage::Cutoff));
    }

    int modulationTarget(int index) const
    {
        const auto found = std::find_if(targets_.begin(), targets_.end(),
            [index](const auto& target) { return target.index == index; });
        if (found == targets_.end()) throw std::logic_error("Missing bass modulation target");
        return static_cast<int>(found - targets_.begin());
    }

    struct Source
    {
        int target = -1;
        float depth = 0;
    };
    struct LfoSettings : Source
    {
        int shape = 0;
        float hertz = 1;
        bool unipolar = false;
    };
    struct EnvelopeSettings : Source
    {
        float attack = 10, decay = 150, sustain = 0.3f, release = 200;
    };

    struct Modulation
    {
        std::array<LfoSettings, LfoCount> lfo;
        std::array<EnvelopeSettings, EnvelopeCount> env;
        Source velocity, wheel;
        float macroTarget = 0;
        std::array<sinwarp::ModRoute, 2> routes{};
        std::array<bool, ModulationEnd> assigned{};
        bool active = false;

        void mark(int index)
        {
            if (index < 0) return;
            assigned[index] = true;
            active = true;
        }
        bool touches(int index) const { return assigned[index]; }
    };

    Modulation readModulation(const mpc::Transport& transport) const
    {
        Modulation result;
        for (int i = 0; i < LfoCount; ++i)
        {
            const int index = lfoParameterStart(i);
            auto& lfo = result.lfo[i];
            lfo.shape = getInt(index);
            lfo.hertz = getBool(index + 2) ? sinwarp::Lfo::syncRate(getInt(index + 3),
                transport.tempoValid ? transport.bpm : 120.0) : parameter(index + 1, 1);
            lfo.unipolar = getBool(index + 4);
            lfo.depth = parameter(index + 6, 0) * 0.01f;
            if (lfo.depth != 0) lfo.target = targetParameter(getInt(index + 5));
            result.mark(lfo.target);
        }
        for (int i = 0; i < EnvelopeCount; ++i)
        {
            const int index = EnvStart + i * EnvStride;
            auto& env = result.env[i];
            env.attack = parameter(index, 10);
            env.decay = parameter(index + 1, 150);
            env.sustain = parameter(index + 2, 30) * 0.01f;
            env.release = parameter(index + 3, 200);
            env.depth = parameter(index + 5, 0) * 0.01f;
            if (env.depth != 0) env.target = targetParameter(getInt(index + 4));
            result.mark(env.target);
        }
        const auto controller = [&](int target, int depth) {
            const float amount = parameter(depth, 0) * 0.01f;
            return Source{amount != 0 ? targetParameter(getInt(target)) : -1, amount};
        };
        result.velocity = controller(VelocityTarget, VelocityDepth);
        result.wheel = controller(WheelTarget, WheelDepth);
        result.mark(result.velocity.target);
        result.mark(result.wheel.target);
        result.macroTarget = parameter(Dirt, 0) * 0.01f;
        result.routes[0] = {targetParameter(getInt(DirtTargetA)), parameter(DirtMinA, 0) * 0.01f,
                           parameter(DirtMaxA, 0) * 0.01f};
        result.routes[1] = {targetParameter(getInt(DirtTargetB)), parameter(DirtMinB, 0) * 0.01f,
                           parameter(DirtMaxB, 0) * 0.01f};
        for (const auto& route : result.routes) result.mark(route.parameter);
        return result;
    }

    float modulated(int index, const Modulation& settings) const
    {
        float offset = 0;
        if (settings.velocity.target == index) offset += velocityAtTick_ * settings.velocity.depth;
        if (settings.wheel.target == index) offset += wheelAtTick_ * settings.wheel.depth;
        for (int i = 0; i < LfoCount; ++i)
            if (settings.lfo[i].target == index) offset += sourceValues_[i] * settings.lfo[i].depth;
        for (int i = 0; i < EnvelopeCount; ++i)
            if (settings.env[i].target == index) offset += sourceValues_[LfoCount + i] * settings.env[i].depth;
        for (const auto& route : settings.routes)
            if (route.parameter == index) offset += route.macroOffset(macroValue_);
        const float normalized = getNormalised(index);
        if (!std::isfinite(normalized)) return param(index).def;
        return param(index).toPlain(std::clamp(normalized + offset, 0.0f, 1.0f));
    }

    void advanceModulation(const Modulation& settings)
    {
        velocityAtTick_ = noteVelocity_;
        wheelAtTick_ = modWheel_;
        for (int i = 0; i < LfoCount; ++i)
        {
            const auto& lfo = settings.lfo[i];
            if (lfo.target >= 0) sourceValues_[i] = lfos_[i].tick(lfo.shape, lfo.hertz, rate_, lfo.unipolar);
        }
        const bool held = std::any_of(voices_.begin(), voices_.end(),
            [](const auto& voice) { return voice.envelope.isHeld(); });
        for (int i = 0; i < EnvelopeCount; ++i)
        {
            auto& env = modEnvelopes_[i];
            if (!held && env.isHeld()) env.noteOff();
            sourceValues_[LfoCount + i] = env.process();
        }
        const float coefficient = -std::expm1(-sinwarp::Lfo::controlFrames / (0.005 * rate_));
        macroValue_ += coefficient * (settings.macroTarget - macroValue_);
    }

    static std::vector<std::string> syncDivisionNames()
    {
        std::vector<std::string> names;
        for (const auto& timing : sinwarp::Lfo::syncDivisions) names.emplace_back(timing.name);
        return names;
    }

    void addAdditionalLfo(int n, std::vector<std::string> targets)
    {
        const std::string prefix = "sw_lfo" + std::to_string(n);
        const std::string label = "LFO " + std::to_string(n);
        addParam(mpc::choiceParam((prefix + "_shape").c_str(), (label + " Shape").c_str(), {"Sine", "Triangle", "Saw", "Square"}, 0));
        addParam(mpc::logParam((prefix + "_rate").c_str(), (label + " Rate").c_str(), 0.02f, 20, 1, "Hz", 2));
        addParam(mpc::boolParam((prefix + "_sync").c_str(), (label + " Sync").c_str(), true));
        addParam(mpc::choiceParam((prefix + "_div").c_str(), (label + " Division").c_str(), syncDivisionNames(), 2));
        addParam(mpc::choiceParam((prefix + "_polarity").c_str(), (label + " Polarity").c_str(), {"Bipolar", "Unipolar"}, 0));
        addParam(mpc::choiceParam((prefix + "_target").c_str(), (label + " Target").c_str(), targets, cutoffTarget(n - 1)));
        addParam(mpc::floatParam((prefix + "_depth").c_str(), (label + " Depth").c_str(), -100, 100, 0, "%", 0));
    }

    void addModulationParameters()
    {
        std::vector<std::string> targets;
        for (const auto& target : targets_) targets.push_back(target.label);
        const auto legacyTargets = std::vector<std::string>(targets.begin(), targets.begin() + 22);
        addParam(mpc::choiceParam("sw_lfo_shape", "LFO Shape", {"Sine", "Triangle", "Saw", "Square"}, 0));
        addParam(mpc::logParam("sw_lfo_rate", "LFO Rate", 0.02f, 20, 1, "Hz", 2));
        addParam(mpc::boolParam("sw_lfo_sync", "Tempo Sync", true));
        addParam(mpc::choiceParam("sw_lfo_div", "Sync Rate", syncDivisionNames(), 2));
        addParam(mpc::choiceParam("sw_lfo_polarity", "LFO Polarity", {"Bipolar", "Unipolar"}, 0));
        auto addTarget = [&](const char* id, const char* name) {
            addParam(mpc::choiceParam(id, name, std::string_view(id).find("dirt") != std::string_view::npos ? legacyTargets : targets, 0));
        };
        addParam(mpc::choiceParam("sw_lfo_target", "LFO Target", targets, cutoffTarget(0)));
        addParam(mpc::floatParam("sw_lfo_depth", "LFO Depth", -100, 100, 0, "%", 0));
        addParam(mpc::floatParam("sw_dirt", "Dirt", 0, 100, 0, "%", 0));
        addTarget("sw_dirt_target_a", "Dirt Target A");
        addParam(mpc::floatParam("sw_dirt_min_a", "Dirt A at 0%", -100, 100, 0, "%", 0));
        addParam(mpc::floatParam("sw_dirt_max_a", "Dirt A at 100%", -100, 100, 0, "%", 0));
        addTarget("sw_dirt_target_b", "Dirt Target B");
        addParam(mpc::floatParam("sw_dirt_min_b", "Dirt B at 0%", -100, 100, 0, "%", 0));
        addParam(mpc::floatParam("sw_dirt_max_b", "Dirt B at 100%", -100, 100, 0, "%", 0));
        for (int n = 2; n <= OriginalLfoCount; ++n) addAdditionalLfo(n, targets);
        for (int n = 1; n <= EnvelopeCount; ++n)
        {
            const std::string prefix = "sw_env" + std::to_string(n);
            const std::string label = "Env " + std::to_string(n);
            addParam(mpc::logParam((prefix + "_attack").c_str(), (label + " Attack").c_str(), 2, 5000, 10, "ms", 0));
            addParam(mpc::logParam((prefix + "_decay").c_str(), (label + " Decay").c_str(), 2, 5000, 150, "ms", 0));
            addParam(mpc::floatParam((prefix + "_sustain").c_str(), (label + " Sustain").c_str(), 0, 100, 30, "%", 0));
            addParam(mpc::logParam((prefix + "_release").c_str(), (label + " Release").c_str(), 5, 5000, 200, "ms", 0));
            addTarget((prefix + "_target").c_str(), (label + " Target").c_str());
            addParam(mpc::floatParam((prefix + "_depth").c_str(), (label + " Depth").c_str(), -100, 100, 0, "%", 0));
        }
        addTarget("sw_velocity_target", "Velocity Target");
        addParam(mpc::floatParam("sw_velocity_depth", "Velocity Depth", -100, 100, 0, "%", 0));
        addParam(mpc::choiceParam("sw_wheel_target", "Mod Wheel Target", targets, modulationTarget(WarpAmount)));
        addParam(mpc::floatParam("sw_wheel_depth", "Mod Wheel Depth", -100, 100, 100, "%", 0));
    }

    static int extraParameter(int stage, int control)
    {
        return ExtraStart + stage * Stage::ExtraCount + control;
    }

    void addStageExtras(int stage)
    {
        const std::string n = std::to_string(stage + 1);
        const std::string prefix = "sw_s" + n + "_";
        addParam(mpc::choiceParam((prefix + "comp_mode").c_str(), ("C" + n + " Mode").c_str(), {"Peak", "RMS", "Punch", "OTT"}, 0));
        addParam(mpc::choiceParam((prefix + "sat_mode").c_str(), ("Sat" + n + " Mode").c_str(), {"Classic", "Tube", "Tape", "Transistor", "Digital"}, 0));
        addParam(mpc::choiceParam((prefix + "clip_mode").c_str(), ("Clip" + n + " Mode").c_str(), {"Soft", "Hard", "Asymmetric", "Fold"}, 0));
        addParam(mpc::choiceParam((prefix + "filter_mode").c_str(), ("F" + n + " Mode").c_str(), {"Low-pass", "High-pass", "Band-pass", "Notch"}, 3));
        addParam(mpc::floatParam((prefix + "character").c_str(), ("Sat" + n + " Char").c_str(), 0, 100, 50, "%", 0));
        addParam(mpc::floatParam((prefix + "clip_shape").c_str(), ("Clip" + n + " Shape").c_str(), 0, 100, 50, "%", 0));
        addParam(mpc::choiceParam((prefix + "slope").c_str(), ("F" + n + " Slope").c_str(), {"12 dB/oct", "24 dB/oct"}, 1));
        addParam(mpc::floatParam((prefix + "comp_wet").c_str(), ("C" + n + " Wet").c_str(), 0, 100, 100, "%", 0));
        addParam(mpc::floatParam((prefix + "knee").c_str(), ("C" + n + " Knee").c_str(), 0, 24, 0, "dB", 1));
        addParam(mpc::floatParam((prefix + "sat_wet").c_str(), ("Sat" + n + " Wet").c_str(), 0, 100, 100, "%", 0));
        addParam(mpc::floatParam((prefix + "clip_wet").c_str(), ("Clip" + n + " Wet").c_str(), 0, 100, 100, "%", 0));
        addParam(mpc::floatParam((prefix + "filter_drive").c_str(), ("F" + n + " Drive").c_str(), 0, 24, 0, "dB", 1));
    }

    static int stageParameter(int stage, int control)
    {
        return StageStart + stage * Stage::Count + control;
    }

    void addStageParameters(int stage)
    {
        const std::string number = std::to_string(stage + 1);
        const std::string prefix = "sw_s" + number + "_";
        const auto label = [&](const char* group, const char* name) {
            return group + number + " " + name;
        };
        using mpc::boolParam;
        using mpc::floatParam;
        using mpc::logParam;
        const float* d = Stage::defaults.data();
        addParam(boolParam((prefix + "enable").c_str(), label("S", "Enabled").c_str(), d[Stage::Enabled] != 0));
        addParam(floatParam((prefix + "input").c_str(), label("S", "Input").c_str(), -24, 24, d[Stage::Input], "dB", 1));
        addParam(floatParam((prefix + "output").c_str(), label("S", "Output").c_str(), -24, 24, d[Stage::Output], "dB", 1));
        addParam(floatParam((prefix + "wet").c_str(), label("S", "Wet").c_str(), 0, 100, d[Stage::Wet], "%", 0));
        addParam(boolParam((prefix + "comp").c_str(), label("S", "Comp").c_str(), d[Stage::Comp] != 0));
        addParam(floatParam((prefix + "threshold").c_str(), label("C", "Threshold").c_str(), -60, 0, d[Stage::Threshold], "dB", 1));
        addParam(floatParam((prefix + "ratio").c_str(), label("C", "Ratio").c_str(), 1, 20, d[Stage::Ratio], ":1", 1));
        addParam(logParam((prefix + "attack").c_str(), label("C", "Attack").c_str(), 0.1f, 100, d[Stage::Attack], "ms", 1));
        addParam(logParam((prefix + "release").c_str(), label("C", "Release").c_str(), 5, 1000, d[Stage::Release], "ms", 0));
        addParam(floatParam((prefix + "makeup").c_str(), label("C", "Makeup").c_str(), 0, 24, d[Stage::Makeup], "dB", 1));
        addParam(boolParam((prefix + "sat").c_str(), label("S", "Saturate").c_str(), d[Stage::Sat] != 0));
        addParam(floatParam((prefix + "sat_drive").c_str(), label("Sat", "Drive").c_str(), 0, 36, d[Stage::SatDrive], "dB", 1));
        addParam(floatParam((prefix + "sat_level").c_str(), label("Sat", "Level").c_str(), -24, 12, d[Stage::SatLevel], "dB", 1));
        addParam(boolParam((prefix + "clip").c_str(), label("S", "Clip").c_str(), d[Stage::Clip] != 0));
        addParam(floatParam((prefix + "clip_ceiling").c_str(), label("Clip", "Limit").c_str(), -36, 0, d[Stage::ClipCeiling], "dB", 1));
        addParam(floatParam((prefix + "clip_drive").c_str(), label("Clip", "Drive").c_str(), 0, 36, d[Stage::ClipDrive], "dB", 1));
        addParam(boolParam((prefix + "filter").c_str(), label("S", "Lowpass").c_str(), d[Stage::Filter] != 0));
        addParam(logParam((prefix + "cutoff").c_str(), label("F", "Cutoff").c_str(), 20, 20000, d[Stage::Cutoff], "Hz", 0));
        addParam(floatParam((prefix + "resonance").c_str(), label("F", "Resonance").c_str(), 0, 100, d[Stage::Resonance], "%", 0));
    }

    struct Voice
    {
        mpc::dsp::ADSR envelope;
        sinwarp::SineWarp warp;
        double phase = 0;
        double step = 0;
        float velocity = 0;
        float fade = 0;
        float fadeStart = 0;
        float last = 0;
        float cleanLast = 0;
        float cleanFadeStart = 0;
        uint64_t order = 0;
        int note = -1;
        int channel = -1;
    };

    static mpc::PluginInfo makeInfo()
    {
        mpc::PluginInfo info;
        info.name = "SinWarp";
        info.vendor = "SinWarp";
        info.uniqueId = MPC_FOURCC('S', 'n', 'W', 'p');
        info.version = 746;
        info.isInstrument = true;
        info.numInputs = 0;
        info.numOutputs = 2;
        return info;
    }

    float parameter(int index, float fallback) const
    {
        const float value = get(index);
        return std::isfinite(value) ? value : fallback;
    }

    float subGain() const
    {
        const float db = parameter(SubVolume, -6);
        return getBool(SubThru) && db > -60 ? std::pow(10.0f, db * 0.05f) : 0.0f;
    }

    float volume() const { return std::pow(10.0f, parameter(Volume, -6) * 0.05f); }

    static void advance(double& phase, double step)
    {
        phase += step;
        if (phase >= 1) phase -= 1;
    }

    Voice& allocate()
    {
        Voice* oldest = &voices_.front();
        Voice* released = nullptr;
        for (auto& voice : voices_)
        {
            if (!voice.envelope.isActive() && voice.fade == 0) return voice;
            if (voice.order < oldest->order) oldest = &voice;
            if (!voice.envelope.isHeld() && (!released || voice.order < released->order))
                released = &voice;
        }
        return released ? *released : *oldest;
    }

    void midi(const mpc::MidiEvent& event)
    {
        if (event.isNoteOn())
        {
            auto& voice = allocate();
            voice.fadeStart = voice.last;
            voice.cleanFadeStart = voice.cleanLast;
            voice.fade = voice.last == 0 && voice.cleanLast == 0 ? 0 : 1;
            voice.envelope.reset();
            voice.envelope.noteOn();
            for (auto& env : modEnvelopes_) env.noteOn();
            voice.warp = {};
            voice.phase = 0;
            const double octave = getBool(BassOctave) ? 0.5 : 1.0;
            voice.step = std::fmin(octave * mpc::noteToHz(event.note()) / rate_, 0.49);
            voice.note = event.note();
            voice.channel = event.channel();
            voice.velocity = event.velocity() / 127.0f;
            noteVelocity_ = voice.velocity;
            voice.order = ++order_;
        }
        else if (event.isNoteOff())
        {
            Voice* oldest = nullptr;
            for (auto& voice : voices_)
                if (voice.channel == event.channel() && voice.note == event.note() &&
                    voice.envelope.isHeld() && (!oldest || voice.order < oldest->order))
                    oldest = &voice;
            if (oldest) oldest->envelope.noteOff();
        }
        else if (event.isController() && event.controller() == 1)
            modWheel_ = event.controllerValue() / 127.0f;
        else if (event.isController() && event.controller() == 121)
            modWheel_ = 0;
        else if (event.isAllNotesOff())
        {
            for (auto& voice : voices_)
            {
                if (voice.channel != event.channel()) continue;
                if (event.data[1] == 120)
                {
                    voice.envelope.reset();
                    voice.fadeStart = voice.last;
                    voice.cleanFadeStart = voice.cleanLast;
                    voice.fade = voice.last == 0 && voice.cleanLast == 0 ? 0 : 1;
                }
                else if (voice.envelope.isHeld()) voice.envelope.noteOff();
            }
        }
    }

    std::array<Stage, StageCount> stages_;
    std::array<Voice, 8> voices_{};
    uint64_t order_ = 0;
    double rate_ = 44100;
    float smoothing_ = 0.0045f;
    float gain_ = 0.501f;
    float sustain_ = 0.8f;
    float warpDepth_ = 0;
    float fmRatio_ = 2;
    float masterMix_ = 1;
    float subGain_ = 0;
    const std::vector<Target> targets_ = modulationTargets();
    std::array<sinwarp::Lfo, LfoCount> lfos_{};
    std::array<mpc::dsp::ADSR, EnvelopeCount> modEnvelopes_{};
    int framesUntilLfoTick_ = 0;
    std::array<float, LfoCount + EnvelopeCount> sourceValues_{};
    float macroValue_ = 0;
    float noteVelocity_ = 0;
    float modWheel_ = 0;
    float velocityAtTick_ = 0;
    float wheelAtTick_ = 0;
};

MPC_PLUGIN_ENTRY(SinWarp)
