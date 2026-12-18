#include "../src/SinWarp.cpp"

#include <cassert>
#include <complex>
#include <numbers>
#include <vector>

struct Render
{
    std::vector<float> left;
    std::vector<float> right;

    Render(SinWarp& synth, int count, std::initializer_list<mpc::MidiEvent> events = {}, double bpm = 0)
        : left(count), right(count)
    {
        float* outputs[] = {left.data(), right.data()};
        mpc::ProcessContext ctx;
        ctx.outputs = outputs;
        ctx.numOutputs = 2;
        ctx.numFrames = count;
        ctx.midi = events.begin();
        ctx.numMidiEvents = static_cast<int>(events.size());
        ctx.transport.tempoValid = bpm > 0;
        ctx.transport.bpm = bpm > 0 ? bpm : 120;
        synth.process(ctx);
        assert(left == right);
        for (float sample : left) assert(std::isfinite(sample) && std::fabs(sample) <= 1);
    }
};

static std::vector<uint8_t> stateFixture(const char* path)
{
    FILE* fixture = std::fopen(path, "rb");
    assert(fixture);
    uint8_t bytes[1024];
    const size_t size = std::fread(bytes, 1, sizeof bytes, fixture);
    assert(std::fclose(fixture) == 0 && size > 0 && size < sizeof bytes);
    return {bytes, bytes + size};
}

static void serialStages(int rate)
{
    using Stage = sinwarp::ProcessingStage;
    constexpr int count = 4;
    constexpr int frames = 4096;
    SinWarp synth, drySynth;
    synth.set(0, 0);
    drySynth.set(0, 0);
    synth.prepare(rate, 128);
    drySynth.prepare(rate, 128);
    assert(synth.numParams() == 5 + count * (Stage::Count + Stage::ExtraCount) + 109);
    std::array<Stage, count> reference;
    auto configure = [&](int stage, Stage::Controls controls) {
        for (int i = 0; i < Stage::Count; ++i)
        {
            const int index = 5 + stage * Stage::Count + i;
            synth.set(index, controls[i]);
            controls[i] = synth.get(index);
        }
        reference[stage].prepare(rate);
        reference[stage].configureOrder(6);
        reference[stage].configure(controls);
        auto extras = Stage::extraDefaults;
        extras[Stage::FilterMode] = 3;
        extras[Stage::FilterSlope] = 1;
        reference[stage].configureExtras(extras);
    };
    for (int stage = 0; stage < count; ++stage)
    {
        assert(synth.get(5 + stage * Stage::Count + Stage::Comp) == 1);
        auto controls = Stage::defaults;
        controls[Stage::Enabled] = 1;
        controls[Stage::Input] = 10 + stage * 3;
        controls[Stage::Wet] = 80 - stage * 10;
        controls[Stage::Cutoff] = 2400 + stage * 700;
        configure(stage, controls);
    }

    const auto note = mpc::MidiEvent::noteOn(0, 69, 127, 31);
    const auto dry = Render(drySynth, frames, {note}).left;
    const auto actual = Render(synth, frames, {note}).left;
    for (int i = 0; i < frames; ++i)
    {
        sinwarp::Stereo expected{dry[i], dry[i]};
        for (auto& stage : reference) expected = stage.process(expected);
        assert(std::abs(actual[i] - std::clamp(expected.left, -1.0f, 1.0f)) < 1e-6f);
    }
    assert(dry != actual);

    const auto state = synth.internalSaveState();
    SinWarp restored;
    restored.prepare(rate, 128);
    assert(restored.internalLoadState(state.data(), state.size()));
    assert(restored.internalSaveState() == state);
    assert(Render(restored, frames, {note}).left == actual);

    for (int stage = 0; stage < count; ++stage)
        synth.set(5 + stage * Stage::Count + Stage::Enabled, 0);
    Render(synth, rate / 100);
    synth.reset();
    assert(Render(synth, frames, {note}).left == dry);
    synth.setProgram(0);
    for (int stage = 0; stage < count; ++stage)
    {
        assert(synth.get(5 + stage * Stage::Count + Stage::Enabled) == 0);
        assert(synth.get(5 + stage * Stage::Count + Stage::Input) == 0);
        assert(synth.get(5 + stage * Stage::Count + Stage::Comp) == 1);
    }
}

static int parameterIndex(const SinWarp& synth, const char* id)
{
    for (int i = 0; i < synth.numParams(); ++i)
        if (synth.param(i).id == id) return i;
    assert(false);
    return -1;
}

static void modulation(int rate)
{
    using sinwarp::Lfo;
    assert(std::abs(Lfo::syncRate(2, 90) - 1.5f) < 1e-6f);
    assert(std::abs(Lfo::syncRate(3, 120) - 4.0f) < 1e-6f);
    assert(std::abs(Lfo::syncRate(2, 0) - 2.0f) < 1e-6f);

    SinWarp synth;
    const auto set = [&](const char* id, float value) { synth.set(parameterIndex(synth, id), value); };
    set("sw_lfo_sync", 0);
    set("sw_warp", sinwarp::SineWarp::Bend);
    set("sw_warp_amt", 40);
    set("sw_s1_enable", 1);
    set("sw_s1_sat_drive", 0);
    synth.prepare(rate, 128);
    const auto note = mpc::MidiEvent::noteOn(0, 49, 127);
    const int frames = rate / 8;
    const auto baseline = Render(synth, frames, {note}).left;

    const int link = parameterIndex(synth, "sw_lfo1_rate_qlink");
    const int rateIndex = parameterIndex(synth, "sw_lfo_rate");
    const int divisionIndex = parameterIndex(synth, "sw_lfo_div");
    const float originalDivision = synth.getNormalised(divisionIndex);
    synth.setNormalised(link, 0.25f);
    assert(synth.getNormalised(rateIndex) == 0.25f);
    assert(synth.getNormalised(divisionIndex) == originalDivision);
    set("sw_lfo_sync", 1);
    assert(synth.hostParameterValue(link) == originalDivision);
    synth.setNormalised(link, synth.param(divisionIndex).toNormalised(4));
    assert(synth.getInt(divisionIndex) == 4);
    assert(synth.getNormalised(rateIndex) == 0.25f);
    set("sw_lfo_sync", 0);
    assert(synth.hostParameterValue(link) == 0.25f);

    set("sw_lfo_target", 1);
    set("sw_lfo_rate", 9);
    set("sw_lfo_depth", 40);
    synth.reset();
    const auto withLfo = Render(synth, frames, {note}).left;
    assert(withLfo != baseline);

    set("sw_dirt", 100);
    set("sw_dirt_target_a", 3);
    set("sw_dirt_max_a", 60);
    synth.reset();
    const auto oneRoute = Render(synth, frames, {note}).left;
    assert(oneRoute != withLfo);
    set("sw_dirt_target_b", 1);
    set("sw_dirt_max_b", -20);
    synth.reset();
    const auto twoRoutes = Render(synth, frames, {note}).left;
    assert(twoRoutes != oneRoute);
    assert(std::abs(synth.get(parameterIndex(synth, "sw_warp_amt")) - 40) < 1e-5f);
    assert(synth.get(parameterIndex(synth, "sw_s1_sat_drive")) == 0);

    const auto assign = [&](const char* id, const char* target) {
        const auto i = parameterIndex(synth, id);
        const auto& choices = synth.param(i).choices;
        const auto choice = std::find(choices.begin(), choices.end(), target);
        assert(choice != choices.end());
        synth.set(i, static_cast<float>(choice - choices.begin()));
    };
    const auto release = mpc::MidiEvent::noteOff(0, 49, frames / 2);
    synth.reset();
    auto previous = Render(synth, frames, {note, release}).left;
    const auto checkRoute = [&](const char* targetId, const char* depthId, const char* target, float depth = -40) {
        assign(targetId, target);
        set(depthId, depth);
        synth.reset();
        const auto next = Render(synth, frames, {note, release}).left;
        float difference = 0;
        for (int i = 0; i < frames; ++i) difference = std::max(difference, std::abs(next[i] - previous[i]));
        assert(difference > 0.0001f);
        previous = next;
    };
    checkRoute("sw_lfo2_target", "sw_lfo2_depth", "S1 Clip Ceiling");
    checkRoute("sw_lfo3_target", "sw_lfo3_depth", "Volume");
    checkRoute("sw_lfo4_target", "sw_lfo4_depth", "S1 Cutoff");
    checkRoute("sw_env1_target", "sw_env1_depth", "S1 Filter Drive", 40);
    checkRoute("sw_env2_target", "sw_env2_depth", "Warp Amount");

    assign("sw_velocity_target", "Warp Amount");
    set("sw_velocity_depth", -30);
    synth.reset();
    const auto velocityOnly = Render(synth, frames, {note, release}).left;
    const auto requireAudibleChange = [](const auto& output, const auto& base, const char* source) {
        float difference = 0;
        for (size_t i = 0; i < output.size(); ++i)
            difference = std::max(difference, std::abs(output[i] - base[i]));
        if (difference > 0.0001f) return;
        std::fprintf(stderr, "%s did not change the rendered signal\n", source);
        std::exit(1);
    };
    requireAudibleChange(velocityOnly, previous, "Note Velocity");
    assign("sw_wheel_target", "S1 Filter Drive");
    set("sw_wheel_depth", 60);
    const auto wheel = mpc::MidiEvent::cc(0, 1, 110, 126);
    synth.reset();
    const auto controllers = Render(synth, frames, {note, wheel, release}).left;
    requireAudibleChange(controllers, velocityOnly, "Mod Wheel CC1");
    assert(std::equal(controllers.begin(), controllers.begin() + 128, velocityOnly.begin()));

    const auto chunk = synth.internalSaveState();
    SinWarp restored;
    assert(restored.internalLoadState(chunk.data(), chunk.size()));
    assert(restored.internalSaveState() == chunk);
    restored.prepare(rate, 128);
    auto partitioned = Render(restored, 127, {note, wheel}).left;
    while (static_cast<int>(partitioned.size()) < frames)
    {
        const int count = std::min(127, frames - static_cast<int>(partitioned.size()));
        const int start = static_cast<int>(partitioned.size());
        auto shiftedWheel = wheel;
        shiftedWheel.sampleOffset -= start;
        auto shifted = release;
        shifted.sampleOffset -= start;
        const auto block = (shiftedWheel.sampleOffset >= 0 && shiftedWheel.sampleOffset < count
            ? Render(restored, count, {shiftedWheel})
            : (shifted.sampleOffset >= 0 && shifted.sampleOffset < count
               ? Render(restored, count, {shifted}) : Render(restored, count))).left;
        partitioned.insert(partitioned.end(), block.begin(), block.end());
    }
    assert(partitioned == controllers);
}

static std::vector<double> bassSpectrum(const std::vector<float>& signal)
{
    constexpr int size = 8192;
    std::vector<std::complex<double>> bins(size);
    for (int i = 0, reverse = 0; i < size; ++i) {
        const double window = 0.5 - 0.5 * std::cos(2 * std::numbers::pi * i / (size - 1));
        bins[reverse] = signal[signal.size() / 2 + i] * window;
        int bit = size / 2;
        for (; reverse & bit; bit >>= 1) reverse ^= bit;
        reverse ^= bit;
    }
    for (int span = 2; span <= size; span *= 2) {
        const auto step = std::polar(1.0, -2 * std::numbers::pi / span);
        for (int start = 0; start < size; start += span) {
            std::complex<double> phase = 1;
            for (int i = start; i < start + span / 2; ++i) {
                const auto odd = phase * bins[i + span / 2];
                bins[i + span / 2] = bins[i] - odd;
                bins[i] += odd;
                phase *= step;
            }
        }
    }
    std::vector<double> power(size / 2);
    for (int i = 1; i < size / 2; ++i) power[i] = std::norm(bins[i]);
    return power;
}

static void factoryPrograms(const std::vector<uint8_t>& legacy)
{
    const auto require = [](bool condition, const char* message) {
        if (!condition) {
            std::fprintf(stderr, "Factory preset test failed: %s\n", message);
            std::exit(1);
        }
    };
    SinWarp synth;
    require(synth.numPrograms() == 56, "expected Pure Sine and 55 bass programs");
    const auto attackAtHalfTime = [&](float shape) {
        mpc::dsp::ADSR env;
        env.setSampleRate(48000.0 / 16);
        env.set(200, 150, .7f, 200, shape);
        env.noteOn();
        for (int i = 0; i < 300; ++i) env.process();
        const float midpoint = env.level();
        for (int i = 0; i < 300; ++i) env.process();
        require(env.level() > .999f, "attack misses its endpoint");
        return midpoint;
    };
    require(attackAtHalfTime(-60) > .66f, "legacy attack lost its fast start");
    require(std::abs(attackAtHalfTime(0) - .5f) < .001f, "midpoint attack shape is not linear");
    require(attackAtHalfTime(60) < .34f, "slow-start attack rises too quickly");
    require(attackAtHalfTime(-100) > attackAtHalfTime(-60), "negative endpoint is not steeper");
    require(attackAtHalfTime(100) < attackAtHalfTime(60), "positive endpoint is not gentler");
    for (double sampleRate : {3000.0, 48000.0}) {
        mpc::dsp::ADSR linear;
        linear.setSampleRate(sampleRate);
        linear.set(200, 150, .7f, 200, 0);
        linear.noteOn();
        const int samples = static_cast<int>(sampleRate / 5);
        for (int i = 1; i <= samples; ++i)
            require(std::abs(linear.process() - static_cast<float>(i) / samples) < 1e-6f,
                "linear attack deviates from a straight ramp");
        require(linear.stage() == mpc::dsp::ADSR::Stage::Decay, "linear attack misses its duration");
    }

    for (float frequency : {55.0f, 550.0f, 6000.0f}) {
        const auto measure = [&](float amplitude, float ratio) {
            sinwarp::OttCompressor compressor;
            compressor.prepare(48000);
            double power = 0;
            for (int i = 0; i < 24000; ++i) {
                const float input = amplitude * std::sin(2 * std::numbers::pi * frequency * i / 48000);
                const auto output = compressor.process({input, input * .5f}, .12f, ratio, .05f, .002f, 1, 0);
                require(std::isfinite(output.left) && output.right == output.left * .5f, "OTT stereo link or stability");
                if (i >= 12000) power += output.left * output.left;
            }
            return power;
        };
        require(measure(.02f, .75f) > measure(.02f, 0) * 2, "OTT failed to lift quiet input");
        require(measure(.85f, .75f) < measure(.85f, 0) * .85, "OTT failed to reduce loud input");
    }
    const auto parameterIndex = [&](const std::string& id) {
        for (int i = 0; i < synth.numParams(); ++i)
            if (synth.param(i).id == id) return i;
        require(false, "parameter missing");
        return -1;
    };
    {
        SinWarp previous, recalled;
        const int shape = parameterIndex("sw_amp_attack_shape");
        const int mode = parameterIndex("sw_s1_comp_mode");
        const int ratio = parameterIndex("sw_s1_ratio");
        previous.set(shape, 80);
        previous.set(mode, 3);
        auto state = previous.internalSaveState();
        require(recalled.internalLoadState(state.data(), state.size()) &&
            recalled.displayText(mode) == "OTT" && std::abs(recalled.get(shape) - 80) < 1e-4f,
            "new OTT or signed attack settings did not recall");
        state.back() = 11;
        require(recalled.internalLoadState(state.data(), state.size()) &&
            recalled.displayText(mode) == "Peak" && recalled.get(ratio) == 20 &&
            std::abs(recalled.get(shape) - 60) < 1e-4f,
            "old attack shape or limiter did not migrate");
    }
    for (int lfo = 1; lfo <= 4; ++lfo) {
        SinWarp timed;
        const std::string prefix = lfo == 1 ? "sw_lfo" : "sw_lfo" + std::to_string(lfo);
        const int division = parameterIndex(prefix + "_div");
        const int sync = parameterIndex(prefix + "_sync");
        const int link = parameterIndex("sw_lfo" + std::to_string(lfo) + "_rate_qlink");
        timed.set(sync, 1);
        for (int index : {8, 14}) {
            timed.setNormalised(link, timed.param(division).toNormalised(static_cast<float>(index)));
            require(timed.getInt(division) == index, "Q-Link did not select the sync division");
            const auto state = timed.internalSaveState();
            SinWarp recalled;
            require(recalled.internalLoadState(state.data(), state.size()) && recalled.getInt(division) == index,
                "extended sync division did not recall");
        }
    }
    {
        SinWarp ordered;
        const int comp = parameterIndex("sw_s1_comp_position");
        const int sat = parameterIndex("sw_s1_sat_position");
        const int filter = parameterIndex("sw_s2_filter_position");
        const int clip = parameterIndex("sw_s2_clip_position");
        const int preset = parameterIndex("sw_s1_order_preset");
        require(ordered.getInt(preset) == 1 && ordered.getInt(comp) == 1 && ordered.getInt(sat) == 0,
            "incorrect default order preset");
        const int expected[][4] = {{1,0,2,3}, {1,0,3,2}, {0,2,3,1}, {0,1,3,2}};
        const char* positions[] = {"sw_s1_comp_position", "sw_s1_sat_position", "sw_s1_clip_position", "sw_s1_filter_position"};
        for (int p = 1; p <= 4; ++p) {
            ordered.set(preset, float(p));
            for (int i = 0; i < 4; ++i)
                require(ordered.getInt(parameterIndex(positions[i])) == expected[p-1][i], "incorrect order preset");
        }
        ordered.set(comp, 1);
        require(ordered.getInt(comp) == 1 && ordered.getInt(sat) == 0, "compressor swap");
        const int firstSlot = parameterIndex("sw_s1_slot1_qlink");
        const int drive = parameterIndex("sw_s1_sat_drive");
        ordered.setNormalised(firstSlot, .5f);
        require(ordered.getNormalised(drive) == .5f && ordered.hostParameterValue(firstSlot) == .5f,
            "Main slot did not follow reordered saturation");
        ordered.set(filter, 2);
        require(ordered.getInt(filter) == 2 && ordered.getInt(clip) == 3, "filter swap");
        require(ordered.getInt(comp) == 1 && ordered.getInt(sat) == 0, "stage orders affect each other");
        const auto state = ordered.internalSaveState();
        SinWarp recalled;
        require(recalled.internalLoadState(state.data(), state.size()) && recalled.internalSaveState() == state,
            "processor positions did not recall");
    }
    for (int index = 0; index < 6; ++index) {
        const float straight = sinwarp::Lfo::syncRate(index, 150);
        require(std::abs(sinwarp::Lfo::syncRate(index + 6, 150) - straight * (2.0f / 3)) < 1e-5f,
            "dotted sync ratio incorrect");
        require(std::abs(sinwarp::Lfo::syncRate(index + 12, 150) - straight * 1.5f) < 1e-5f,
            "triplet sync ratio incorrect");
    }
    const auto checkInitRoutes = [&] {
        for (int stage = 1; stage <= 4; ++stage) {
            const auto number = std::to_string(stage);
            const int index = parameterIndex(stage == 1 ? "sw_lfo_target" : "sw_lfo" + number + "_target");
            require(synth.displayText(index) == "S" + number + " Cutoff", "incorrect init LFO target");
            const int depth = parameterIndex(stage == 1 ? "sw_lfo_depth" : "sw_lfo" + number + "_depth");
            require(synth.get(depth) == 0, "incorrect init LFO depth");
            const auto syncId = stage == 1 ? "sw_lfo_sync" : "sw_lfo" + number + "_sync";
            require(synth.getBool(parameterIndex(syncId)), "incorrect init LFO sync");
            require(synth.get(parameterIndex("sw_s" + number + "_enable")) == 0, "init stage enabled");
            require(synth.getInt(parameterIndex("sw_s" + number + "_filter_mode")) == 3, "incorrect init filter type");
            require(synth.getInt(parameterIndex("sw_s" + number + "_slope")) == 1, "incorrect init filter slope");
        }
        require(synth.displayText(parameterIndex("sw_wheel_target")) == "Warp Amount", "incorrect init mod wheel target");
        require(synth.get(parameterIndex("sw_wheel_depth")) == 100, "incorrect init mod wheel depth");
        for (const char* id : {"sw_amp_attack_shape", "sw_env1_attack_shape", "sw_env2_attack_shape"})
            require(synth.get(parameterIndex(id)) == 0, "incorrect init attack shape");
    };
    constexpr int rate = 48000, frames = 48000;
    const int octave = parameterIndex("sw_bass_octave");
    checkInitRoutes();
    require(synth.getBool(octave), "new instance octave");
    const auto render = [&](SinWarp& instrument, int note) {
        instrument.prepare(rate, 256);
        return Render(instrument, frames, {mpc::MidiEvent::noteOn(0, note, 110)}, 150).left;
    };
    std::vector<float> init = render(synth, 36);
    {
        SinWarp layered;
        layered.set(parameterIndex("sw_warp"), 2);
        layered.set(parameterIndex("sw_warp_amt"), 76);
        layered.set(parameterIndex("sw_s1_enable"), 1);
        layered.set(parameterIndex("sw_s1_filter_mode"), 1);
        layered.set(parameterIndex("sw_s1_cutoff"), 900);
        const auto filtered = render(layered, 36);
        layered.set(parameterIndex("sw_sub_thru"), 1);
        layered.set(parameterIndex("sw_sub_volume"), 0);
        const auto combined = render(layered, 36);
        for (int i = 0; i < frames; ++i)
            require(std::abs(combined[i] - filtered[i] - init[i]) < 1e-5f, "Sub Thru bypass");
    }
    synth.set(octave, 0);
    require(init == render(synth, 24), "octave drop differs from transposing a key");
    SinWarp legacyPatch;
    require(legacyPatch.internalLoadState(legacy.data(), legacy.size()), "legacy state load");
    require(!legacyPatch.getBool(octave), "legacy patch transposed");
    require(std::abs(legacyPatch.get(parameterIndex("sw_amp_attack_shape")) + 60) < 1e-4f, "legacy attack changed");
    std::vector<int> bypasses;
    for (int stage = 1; stage <= 4; ++stage)
        for (const char* name : {"enable", "comp", "sat", "clip", "filter"})
            bypasses.push_back(parameterIndex("sw_s" + std::to_string(stage) + "_" + name));

    bool bankValid = true;
    int movingPresets = 0;
    std::vector<std::vector<double>> fingerprints;
    const auto difference = [&](const auto& reference, const auto& compared) {
        double power = 0, delta = 0;
        for (int frame = 0; frame < frames; ++frame) {
            const double sample = reference[frame], residual = sample - compared[frame];
            power += sample * sample;
            delta += residual * residual;
        }
        return std::sqrt(delta / power);
    };
    for (int i = 0; i < synth.numPrograms(); ++i)
    {
        synth.setProgram(i);
        if (i == 0) checkInitRoutes();
        const auto state = synth.internalSaveState();
        SinWarp recalled;
        require(recalled.internalLoadState(state.data(), state.size()), "state load");
        require(recalled.internalSaveState() == state, "state round trip");
        const auto reference = render(synth, 36);
        require(render(recalled, 36) == reference, "recalled audio differs");
        if (i == 1 || i == 2) {
            const int order = parameterIndex("sw_s1_chain");
            const int position = parameterIndex("sw_s1_comp_position");
            require(synth.getInt(position) == (i == 1 ? 0 : 3), "wrong factory processor order");
            const int saved = synth.getInt(order);
            synth.set(order, 0);
            require(render(synth, 36) != reference, "reordered chain did not change the audio");
            synth.set(order, static_cast<float>(saved));
        }
        if (i == 0) {
            require(reference == init, "Pure Sine parameter defaults differ");
            continue;
        }

        float peak = 0, minRms = 1, maxDc = 0;
        for (int note : {28, 36, 43}) {
            const auto signal = note == 36 ? reference : render(synth, note);
            double power = 0, sum = 0;
            for (float sample : signal) {
                require(std::isfinite(sample), "non-finite output");
                peak = std::max(peak, std::abs(sample));
                sum += sample;
                power += sample * sample;
            }
            minRms = std::min(minRms, static_cast<float>(std::sqrt(power / frames)));
            maxDc = std::max(maxDc, static_cast<float>(std::abs(sum) / frames));
        }
        double weakest = 1;
        int weakestIndex = 0;
        for (const int index : bypasses) {
            require(synth.getBool(index) && recalled.getBool(index), "inactive processor");
            synth.set(index, 0, false);
            const auto bypassed = render(synth, 36);
            synth.set(index, 1, false);
            const double change = difference(reference, bypassed);
            if (synth.param(index).id.ends_with("_enable") && change < weakest) {
                weakest = change;
                weakestIndex = index;
            }
        }
        for (const char* id : {"sw_lfo_depth", "sw_lfo2_depth", "sw_lfo3_depth", "sw_lfo4_depth", "sw_env1_depth", "sw_env2_depth"}) synth.set(parameterIndex(id), 0, false);
        const double motion = difference(reference, render(synth, 36));
        if (motion > .02) ++movingPresets;

        const auto spectrum = bassSpectrum(reference);
        double total = 0, low = 0;
        std::vector<double> fingerprint;
        fingerprint.reserve(spectrum.size());
        for (size_t bin = 0; bin < spectrum.size(); ++bin) {
            total += spectrum[bin];
            if (bin <= 20) low += spectrum[bin]; // approximately 120 Hz
        }
        for (double power : spectrum) fingerprint.push_back(std::sqrt(power / total));
        double closest = 1;
        for (const auto& other : fingerprints) {
            double delta = 0;
            for (size_t bin = 0; bin < fingerprint.size(); ++bin)
                delta += std::pow(fingerprint[bin] - other[bin], 2);
            closest = std::min(closest, std::sqrt(delta));
        }
        fingerprints.push_back(std::move(fingerprint));
        std::fprintf(stderr, "%s\t%.4f\t%.4f\t%.5f\t%.4f\t%s\t%.4f\t%.4f\t%.4f\n",
            synth.programName(i), peak, minRms, maxDc, weakest, synth.param(weakestIndex).id.c_str(),
            motion, low / total, closest);
        bankValid &= peak > .08f && peak < .99f && minRms > .006f && maxDc < .02f && weakest > .015;
    }
    require(bankValid, "bank level, DC or bypass check failed");
    require(movingPresets >= 45, "fewer than 75% of patches show modulation");

}

int main(int argc, char** argv)
{
    if (argc != 3) return 1;
    const auto legacy = stateFixture(argv[1]);
    const auto phase2 = stateFixture(argv[2]);
    factoryPrograms(legacy);

    for (int rate : {44100, 48000, 96000})
    {
        serialStages(rate);
        modulation(rate);
        SinWarp synth;
        synth.set(0, 0);
        synth.set(3, 100);
        synth.prepare(rate, 128);
        const int offset = 39;
        const Render tone(synth, rate, {mpc::MidiEvent::noteOn(0, 69, 127, offset)});
        for (int i = 0; i <= offset; ++i) assert(tone.left[i] == 0);
        for (int i = rate / 10; i < rate; ++i)
        {
            const double expected = 0.1 * std::sin(6.283185307179586 * 220 * (i - offset) / rate);
            assert(std::fabs(tone.left[i] - expected) < 1e-5);
        }
        const Render release(synth, rate / 3, {mpc::MidiEvent::noteOff(0, 69)});
        assert(std::fabs(release.left[0]) > 0.001f);
        assert(release.left.back() == 0);

        const auto state = synth.internalSaveState();
        SinWarp recalled;
        assert(recalled.internalLoadState(state.data(), state.size()));
        assert(recalled.internalSaveState() == state);
        recalled.prepare(rate, 128);
        assert(Render(recalled, rate, {mpc::MidiEvent::noteOn(0, 69, 127, offset)}).left == tone.left);

        SinWarp processed;
        processed.prepare(rate, 128);
        processed.set(5, 1);
        processed.set(6, 12);
        processed.set(23, 60);
        constexpr int extras = 5 + 4 * sinwarp::ProcessingStage::Count;
        constexpr int warp = extras + 4 * sinwarp::ProcessingStage::ExtraCount;
        processed.set(extras + sinwarp::ProcessingStage::SatMode, 2);
        processed.set(extras + sinwarp::ProcessingStage::FilterSlope, 1);
        processed.set(warp, sinwarp::SineWarp::FM);
        processed.set(warp + 1, 65);
        processed.set(warp + 2, 3);
        const int masterMix = warp + 3;
        const int preset = warp + 4;
        processed.set(preset + 1, 3);
        const int stage2 = 5 + sinwarp::ProcessingStage::Count;
        assert(processed.get(stage2 + sinwarp::ProcessingStage::Ratio) == 8);
        assert(processed.get(preset) == 0);
        processed.set(stage2 + sinwarp::ProcessingStage::Ratio, 5);
        assert(processed.get(preset + 1) == 0);
        processed.set(preset, 2);
        processed.set(masterMix, 55);
        const auto processedState = processed.internalSaveState();
        SinWarp restored;
        restored.prepare(rate, 128);
        assert(restored.internalLoadState(processedState.data(), processedState.size()));
        assert(restored.internalSaveState() == processedState);
        const auto note = mpc::MidiEvent::noteOn(0, 69, 127, offset);
        const auto result = Render(processed, 1024, {note}).left;
        assert(result == Render(restored, 1024, {note}).left);
        SinWarp defaultDry;
        defaultDry.prepare(rate, 128);
        assert(result != Render(defaultDry, 1024, {note}).left);

        processed.set(masterMix, 0);
        processed.reset();
        defaultDry.reset();
        assert(Render(processed, 1024, {note}).left == Render(defaultDry, 1024, {note}).left);

        restored.set(5 + sinwarp::ProcessingStage::Count, 1);
        restored.set(6 + 2 * sinwarp::ProcessingStage::Count, 15);
        assert(restored.internalLoadState(phase2.data(), phase2.size()));
        assert(restored.get(masterMix) == 100 && restored.get(preset) == 0);
        assert(restored.get(warp) == 0 && restored.get(extras + sinwarp::ProcessingStage::SatMode) == 0);
        assert(restored.get(5) == 1 && restored.get(6) == 12);
        assert(restored.get(5 + sinwarp::ProcessingStage::Comp) == 1);
        assert(std::abs(restored.get(23) - 60) < 0.001f);
        assert(restored.get(5 + sinwarp::ProcessingStage::Count) == 0);
        assert(restored.get(6 + 2 * sinwarp::ProcessingStage::Count) == 0);

        assert(restored.internalLoadState(legacy.data(), legacy.size()));
        restored.reset();
        assert(restored.get(5) == 0 && restored.get(6) == 0 && restored.get(23) == 0);
        assert(std::fabs(restored.get(0) + 12) < 0.001f);
        assert(std::fabs(restored.get(1) - 25) < 0.001f);
        SinWarp dryReference;
        dryReference.set(0, -12);
        dryReference.set(1, 25);
        dryReference.prepare(rate, 128);
        assert(Render(restored, 1024, {note}).left == Render(dryReference, 1024, {note}).left);

        synth.reset();
        const Render chord(synth, 1024, {
            mpc::MidiEvent::noteOn(0, 48, 127), mpc::MidiEvent::noteOn(0, 52, 127),
            mpc::MidiEvent::noteOn(0, 55, 127), mpc::MidiEvent::noteOn(0, 59, 127),
            mpc::MidiEvent::noteOn(0, 62, 127), mpc::MidiEvent::noteOn(0, 64, 127),
            mpc::MidiEvent::noteOn(0, 67, 127), mpc::MidiEvent::noteOn(0, 72, 127)});
        const Render stolen(synth, 128, {mpc::MidiEvent::noteOn(0, 76, 127)});
        assert(std::fabs(stolen.left.front() - chord.left.back()) < 0.10f);
        const mpc::MidiEvent silence{17, {0xb0, 120, 0}, 3};
        assert(Render(synth, rate / 100, {silence}).left.back() == 0);
    }
    std::puts("PASS: sine, MIDI offsets, note release, routing, bypass, modulation, state recall and voice handling at 44.1/48/96 kHz");
}
