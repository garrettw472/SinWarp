// dsp/adsr.h - ADSR envelope with analogue-style exponential curves.
//
// SPDX-License-Identifier: MIT
//
// Usage:
//   mpc::dsp::ADSR env;
//   prepare():   env.setSampleRate(sr);
//   per block:   env.set(attackMs, decayMs, sustain01, releaseMs);   // cheap enough per block
//   note on:     env.noteOn();            // retriggers from the current level (no click)
//   note off:    env.noteOff();           // goes to Release from wherever it is
//   per sample:  float a = env.process(); // 0..1
//   voice free?  if (!env.isActive()) ...  // true once release has decayed to silence
//   panic:       env.reset();             // instant silence
// No allocation. Attack shape defaults to a fast-start exponential and can be
// adjusted through linear to slow-start. Decay and release remain exponential.

#ifndef MPC_DSP_ADSR_H
#define MPC_DSP_ADSR_H

#include <cmath>

namespace mpc {
namespace dsp {

class ADSR
{
public:
    enum class Stage { Idle = 0, Attack, Decay, Sustain, Release };

    static constexpr float legacyAttackShape = -60.0f;
    void setSampleRate(double sr) { sr_ = (float)sr; set(attackMs_, decayMs_, sustain_, releaseMs_, attackShape_); }

    void set(float attackMs, float decayMs, float sustain, float releaseMs, float attackShape = legacyAttackShape)
    {
        attackMs_ = attackMs; decayMs_ = decayMs; sustain_ = sustain < 0.0f ? 0.0f : (sustain > 1.0f ? 1.0f : sustain); releaseMs_ = releaseMs;
        attackShape_ = attackShape;
        const double samples = static_cast<double>(attackMs) * sr_ / 1000.0;
        if (samples < 1.0)
        {
            attackCoef_ = 0;
            attackBase_ = 1;
        }
        else if (attackShape == 0.0f)
        {
            attackCoef_ = 1.0f;
            attackBase_ = 1.0 / samples;
        }
        else
        {
            // Normalize the exponential to reach full level at the selected attack time.
            const double curvature = attackShape * (std::log(1.0 + 1.0 / 0.3) / 60.0);
            const double step = curvature / samples;
            attackCoef_ = std::exp(step);
            attackBase_ = std::expm1(step) / std::expm1(curvature);
        }
        decayCoef_   = coef(decayMs,   kDecayRatio);
        decayBase_   = (sustain_ - kDecayRatio) * (1.0f - decayCoef_);
        releaseCoef_ = coef(releaseMs, kDecayRatio);
        releaseBase_ = -kDecayRatio * (1.0f - releaseCoef_);
    }
    void setAttack(float ms)  { set(ms, decayMs_, sustain_, releaseMs_, attackShape_); }
    void setDecay(float ms)   { set(attackMs_, ms, sustain_, releaseMs_, attackShape_); }
    void setSustain(float s)  { set(attackMs_, decayMs_, s, releaseMs_, attackShape_); }
    void setRelease(float ms) { set(attackMs_, decayMs_, sustain_, ms, attackShape_); }

    void noteOn() { attackLevel_ = level_; stage_ = Stage::Attack; }
    void noteOff() { if (stage_ != Stage::Idle) stage_ = Stage::Release; }
    void reset() { stage_ = Stage::Idle; level_ = 0.0f; }

    bool isActive() const { return stage_ != Stage::Idle; }
    bool isReleasing() const { return stage_ == Stage::Release; }
    bool isHeld() const { return stage_ == Stage::Attack || stage_ == Stage::Decay || stage_ == Stage::Sustain; }
    Stage stage() const { return stage_; }
    float level() const { return level_; }

    float process()
    {
        switch (stage_)
        {
            case Stage::Idle: break;
            case Stage::Attack:
                attackLevel_ = attackBase_ + attackLevel_ * attackCoef_;
                if (attackLevel_ >= 1.0 - 1e-12) { level_ = 1.0f; stage_ = Stage::Decay; }
                else level_ = static_cast<float>(attackLevel_);
                break;
            case Stage::Decay:
                level_ = decayBase_ + level_ * decayCoef_;
                if (level_ <= sustain_) { level_ = sustain_; stage_ = Stage::Sustain; }
                break;
            case Stage::Sustain:
                level_ = sustain_;
                break;
            case Stage::Release:
                level_ = releaseBase_ + level_ * releaseCoef_;
                if (level_ <= kSilence) { level_ = 0.0f; stage_ = Stage::Idle; }
                break;
        }
        return level_;
    }

private:
    static constexpr float kDecayRatio  = 0.0001f;   // undershoot target: smaller = more exponential
    static constexpr float kSilence     = 0.0005f;   // -66 dB: voice is considered finished

    float coef(float ms, float targetRatio) const
    {
        const float samples = ms * 0.001f * sr_;
        if (samples < 1.0f) return 0.0f;
        return std::exp(-std::log((1.0f + targetRatio) / targetRatio) / samples);
    }

    float sr_ = 44100.0f;
    float attackMs_ = 5.0f, decayMs_ = 100.0f, sustain_ = 0.8f, releaseMs_ = 100.0f;
    float attackShape_ = legacyAttackShape;
    double attackLevel_ = 0, attackCoef_ = 0, attackBase_ = 1;
    float decayCoef_ = 0.0f, decayBase_ = 0.8f, releaseCoef_ = 0.0f, releaseBase_ = 0.0f;
    Stage stage_ = Stage::Idle;
    float level_ = 0.0f;
};

} // namespace dsp
} // namespace mpc

#endif // MPC_DSP_ADSR_H
