#ifndef SINWARP_SOURCE
#define SINWARP_SOURCE "../src/SinWarp.cpp"
#endif
#include SINWARP_SOURCE

#include <algorithm>
#include <chrono>

int main(int argc, char** argv)
{
    using Clock = std::chrono::steady_clock;
    constexpr int frames = 128;
    constexpr int blocks = 16000;
    SinWarp synth;
    if (argc == 3 && (std::strcmp(argv[1], "--state") == 0 || std::strcmp(argv[1], "--wet-state") == 0))
    {
        synth.set(0, -12);
        synth.set(1, 25);
        if (std::strcmp(argv[1], "--wet-state") == 0)
        {
            synth.set(5, 1);
            synth.set(6, 12);
            synth.set(23, 60);
        }
        const auto state = synth.internalSaveState();
        FILE* file = std::fopen(argv[2], "wb");
        if (!file) return 1;
        const bool complete = std::fwrite(state.data(), 1, state.size(), file) == state.size();
        return std::fclose(file) != 0 || !complete;
    }
    const bool wet = argc == 2 && std::strcmp(argv[1], "--wet") == 0;
    const bool full = argc == 2 && std::strcmp(argv[1], "--full") == 0;
    if (full)
    {
        const auto set = [&](const std::string& id, float value) {
            for (int i = 0; i < synth.numParams(); ++i)
                if (synth.param(i).id == id)
                {
                    synth.set(i, value);
                    return;
                }
            std::fprintf(stderr, "Missing benchmark parameter: %s\n", id.c_str());
            std::exit(1);
        };
        set("sw_warp", 3);
        set("sw_warp_amt", 55);
        for (int stage = 1; stage <= 4; ++stage)
        {
            const auto prefix = "sw_s" + std::to_string(stage) + "_";
            set(prefix + "enable", 1);
            set(prefix + "sat_mode", 2);
            set(prefix + "clip_mode", 1);
            set(prefix + "slope", 1);
        }
        set("sw_lfo_target", 3);
        set("sw_lfo_depth", 12);
        set("sw_lfo2_target", 5);
        set("sw_lfo2_depth", 15);
        set("sw_lfo3_target", 1);
        set("sw_lfo3_depth", 10);
        set("sw_env1_target", 6);
        set("sw_env1_depth", 15);
        set("sw_env2_target", 4);
        set("sw_env2_depth", 12);
    }
    std::array<mpc::MidiEvent, 8> notes;
    for (int i = 0; i < 8; ++i)
        notes[i] = mpc::MidiEvent::noteOn(0, 45 + 4 * i, 127);

    float left[frames], right[frames];
    float* outputs[] = {left, right};
    mpc::ProcessContext ctx;
    ctx.outputs = outputs;
    ctx.numOutputs = 2;
    ctx.numFrames = frames;

    std::array<double, 5> timings;
    float checksum = 0;
    for (double& elapsed : timings)
    {
        synth.prepare(48000, frames);
        if (wet) synth.set(5, 1);
        ctx.midi = notes.data();
        ctx.numMidiEvents = static_cast<int>(notes.size());
        synth.process(ctx);
        ctx.numMidiEvents = 0;
        for (int i = 0; i < 100; ++i) synth.process(ctx);

        const auto start = Clock::now();
        for (int i = 0; i < blocks; ++i)
        {
            synth.process(ctx);
            checksum += left[i % frames] + right[(i + 1) % frames];
        }
        elapsed = std::chrono::duration<double, std::nano>(Clock::now() - start).count() /
                  (blocks * frames);
    }
    std::sort(timings.begin(), timings.end());
    std::printf("%s median %.2f ns/frame (range %.2f–%.2f), checksum %.5f\n",
        full ? "Four stages + modulation" : (wet ? "One stage" : "Dry"), timings[2], timings.front(), timings.back(), checksum);
}
