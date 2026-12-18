#include "../src/ProcessingStage.hpp"
#include "../src/SineWarp.hpp"
#include <cassert>
#include <cstdio>
#include <limits>

using namespace sinwarp;

static float response(float hz, float rate)
{
    Lowpass filter;
    const auto coeff = Lowpass::Coefficients::make(1000, 1.41421356f, rate);
    float power = 0;
    const int frames = static_cast<int>(rate);
    for (int i = 0; i < frames; ++i)
    {
        const float y = filter.process(std::sin(6.28318530718 * hz * i / rate), coeff);
        if (i >= frames / 2) power += y * y;
    }
    return std::sqrt(4 * power / frames);
}

static void verifyAliasReduction()
{
    constexpr int rate = 48000;
    ProcessingStage stage;
    stage.prepare(rate);
    auto controls = ProcessingStage::defaults;
    controls[ProcessingStage::Enabled] = 1;
    controls[ProcessingStage::Comp] = controls[ProcessingStage::Sat] = controls[ProcessingStage::Filter] = 0;
    controls[ProcessingStage::ClipCeiling] = -12;
    stage.configure(controls);
    auto modes = ProcessingStage::extraDefaults;
    modes[ProcessingStage::ClipMode] = 1;
    stage.configureExtras(modes);
    double rawI = 0, rawQ = 0, filteredI = 0, filteredQ = 0;
    for (int i = 0; i < 8192; ++i)
    {
        const double phase = SineWarp::tau * i / rate;
        const float x = std::sin(phase * 9000 + 0.13);
        const float raw = SoftClipper::process(x, 1, dbGain(-12), 1);
        const float filtered = stage.process({x, x}).left;
        if (i < 4096) continue;
        const double inPhase = std::cos(phase * 21000);
        const double quadrature = std::sin(phase * 21000);
        rawI += raw * inPhase;
        rawQ += raw * quadrature;
        filteredI += filtered * inPhase;
        filteredQ += filtered * quadrature;
    }
    const double change = 20.0 * std::log10(std::hypot(filteredI, filteredQ) / std::hypot(rawI, rawQ));
    std::printf("Hard clip 21 kHz alias bin at 48 kHz: %+.2f dB with grouped 2x path\n", change);
    assert(change < -3);
}

int main()
{
    for (float rate : {44100.0f, 48000.0f, 96000.0f})
    {
        for (int mode = SineWarp::Sync; mode <= SineWarp::Fold; ++mode)
        {
            SineWarp warp;
            double difference = 0;
            for (int i = 0; i < 4096; ++i)
            {
                const double step = 440.0 / rate;
                const double phase = i * step - std::floor(i * step);
                const float sample = warp.process(phase, step, mode, 0.9f, 2.0f);
                assert(std::isfinite(sample) && std::abs(sample) <= 1.00001f);
                difference += std::abs(sample - std::sin(SineWarp::tau * phase));
                assert(SineWarp{}.process(phase, step, mode, 0, 2) ==
                       SineWarp{}.process(phase, step, SineWarp::Off, 1, 2));
            }
            assert(difference / 4096 > 0.025);
        }

        for (int mode = 1; mode <= 3; ++mode)
        {
            PeakCompressor alternate;
            const float attack = PeakCompressor::coefficient(10, rate);
            const float release = PeakCompressor::coefficient(100, rate);
            for (int i = 0; i < rate; ++i)
                alternate.process({1, 0.5}, 0.1f, 0.75f, attack, release, 1, mode, 6);
            const float expected = mode == 3 ? 0.1f : std::pow(0.1f, 0.75f);
            assert(std::abs(alternate.gain - expected) < 1e-4f);
        }

        for (int mode = 1; mode <= 4; ++mode)
            for (int i = -128; i <= 128; ++i)
            {
                const float x = i / 8.0f;
                assert(std::abs(Saturator::process(x, 30, 0.7f, mode, 0.75f)) <= 0.70001f);
                if (mode <= 3)
                    assert(std::abs(SoftClipper::process(x, 30, 0.5f, mode, 0.75f)) <= 0.50001f);
            }

        for (int mode = 1; mode <= 3; ++mode)
        {
            Lowpass filter;
            const auto coeff = Lowpass::Coefficients::make(1000, 1.41421356f, rate);
            float sum = 0;
            for (int i = 0; i < rate; ++i)
            {
                const float sample = std::sin(SineWarp::tau * 1000 * i / rate);
                const float y = filter.process(sample, coeff, mode);
                if (i >= rate / 2) sum += y * y;
            }
            const float magnitude = std::sqrt(4 * sum / rate);
            if (mode == 3) assert(magnitude < 0.001f);
            else assert(std::abs(magnitude - 0.7071f) < 0.002f);
        }

        PeakCompressor compressor;
        const float attack = PeakCompressor::coefficient(10, rate);
        const float release = PeakCompressor::coefficient(100, rate);
        const float threshold = dbGain(-20);
        const float sustained = std::pow(threshold, 0.75f);
        auto feed = [&](float peak) {
            const Stereo y = compressor.process({peak, peak / 2}, threshold, 0.75f, attack, release, 1);
            assert(y.right == y.left / 2);
            return y.left;
        };
        assert(feed(0.05f) == 0.05f);
        for (int i = 0; i < std::lround(rate * 0.01); ++i) feed(1);
        assert(std::abs(compressor.gain - mix(sustained, 1, std::exp(-1.0f))) < 1e-4f);
        for (int i = 0; i < rate / 2; ++i) feed(1);
        assert(std::abs(compressor.gain - sustained) < 1e-5f);
        for (int i = 0; i < std::lround(rate * 0.1); ++i) feed(0);
        assert(std::abs(compressor.gain - mix(1, sustained, std::exp(-1.0f))) < 1e-4f);
        assert(PeakCompressor{}.process({1, 0.5f}, threshold, 0, attack, release, 2).left == 2);

        float previous = 0;
        for (int i = 0; i <= 400; ++i)
        {
            const float x = i / 100.0f;
            const float y = Saturator::process(x, 1, 1);
            assert(y >= previous - 1e-6f && y <= 1.000001f);
            assert(std::abs(y - std::tanh(x)) < 0.025f);
            assert(y == -Saturator::process(-x, 1, 1));
            previous = y;
            const float clipped = SoftClipper::process(x, 2, 0.5f);
            assert(clipped <= 0.5f && clipped == -SoftClipper::process(-x, 2, 0.5f));
            if (x < 0.18f) assert(clipped == 2 * x);
        }
        assert(response(100, rate) > 0.99f);
        assert(std::abs(response(1000, rate) - 0.7071f) < 0.002f);
        assert(response(10000, rate) < 0.02f);

        ProcessingStage stage;
        stage.prepare(rate);
        auto controls = ProcessingStage::defaults;
        stage.configure(controls);
        assert(stage.process({0.25f, -0.5f}).right == -0.5f);
        controls[ProcessingStage::Enabled] = 1;
        controls[ProcessingStage::Comp] = controls[ProcessingStage::Sat] =
            controls[ProcessingStage::Clip] = controls[ProcessingStage::Filter] = 0;
        controls[ProcessingStage::Input] = controls[ProcessingStage::Output] = 6;
        controls[ProcessingStage::Wet] = 50;
        stage.configure(controls);
        const Stereo start = stage.process({0.1f, -0.1f});
        assert(start.left > 0.1f && start.left < 0.101f);
        for (int i = 0; i < rate / 10; ++i) stage.process({0.1f, -0.1f});
        assert(std::abs(stage.process({0.1f, -0.1f}).left -
               mix(0.1f, 0.1f * dbGain(12), 0.5f)) < 1e-6f);
        controls[ProcessingStage::Wet] = 0;
        stage.configure(controls);
        assert(stage.process({0.1f, 0}).left > 0.2f);
        for (int i = 0; i < rate / 4; ++i) stage.process({0.1f, 0});
        assert(std::abs(stage.process({0.1f, 0}).left - 0.1f) < 1e-6f);
        controls[ProcessingStage::Enabled] = 0;
        stage.configure(controls);
        for (int i = 0; i < rate / 100; ++i) stage.process({0.1f, 0});
        assert(stage.process({0.1f, 0}).left == 0.1f);

        controls = ProcessingStage::defaults;
        controls[ProcessingStage::Enabled] = 1;
        controls[ProcessingStage::Filter] = 0;
        stage.configure(controls);
        float dc = 0;
        for (int i = 0; i < rate; ++i)
        {
            const float x = i % 32 < 16 ? 0.2f : -0.2f;
            const auto y = stage.process({x, -x});
            assert(y.left == -y.right);
            if (i >= 1024 && i < 41984) dc += y.left;
        }
        assert(std::abs(dc / 40960) < 1e-4f);

        controls[ProcessingStage::Filter] = 1;
        controls[ProcessingStage::Resonance] = 100;
        controls[ProcessingStage::Input] = controls[ProcessingStage::Output] = 24;
        controls[ProcessingStage::Threshold] = -60;
        controls[ProcessingStage::Ratio] = 20;
        controls[ProcessingStage::Attack] = 0.1f;
        controls[ProcessingStage::Release] = 1000;
        controls[ProcessingStage::Makeup] = 24;
        controls[ProcessingStage::SatDrive] = controls[ProcessingStage::ClipDrive] = 36;
        for (int i = 0; i < rate * 3; ++i)
        {
            if (i % 16 == 0)
            {
                controls[ProcessingStage::Cutoff] = i % 32 ? 20000 : 20;
                stage.configure(controls);
            }
            const float x = i % 17 ? (i % 2 ? 16.0f : -16.0f) : std::numeric_limits<float>::infinity();
            const Stereo y = stage.process({x, std::numeric_limits<float>::quiet_NaN()});
            assert(std::isfinite(y.left) && std::abs(y.left) <= 16.0001f && y.right == 0);
        }
    }
    verifyAliasReduction();
    std::puts("PASS: warp and expanded modes, compressor timing/ratio/link, saturation, clipping, filter, bypass, mix, smoothing, DC and stress at 44.1/48/96 kHz");
}
