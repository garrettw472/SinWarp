#include "mpc_vst2_abi.h"

#include <dlfcn.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

static VstTimeInfo timeInfo{};

static VstIntPtr host(AEffect*, int op, int, VstIntPtr, void*, float)
{
    if (op == audioMasterVersion) return 2400;
    if (op == audioMasterGetTime) return reinterpret_cast<VstIntPtr>(&timeInfo);
    return 0;
}

static void expect(bool condition, const char* message)
{
    if (condition) return;
    std::fprintf(stderr, "%s\n", message);
    std::exit(1);
}

static void midi(AEffect* effect, int status, int note, int velocity, int offset)
{
    VstMidiEvent message{};
    message.type = kVstMidiType;
    message.byteSize = sizeof(message);
    message.deltaFrames = offset;
    message.midiData[0] = status;
    message.midiData[1] = note;
    message.midiData[2] = velocity;
    VstEvents events{};
    events.numEvents = 1;
    events.events[0] = reinterpret_cast<VstEvent*>(&message);
    effect->dispatcher(effect, effProcessEvents, 0, 0, &events, 0);
}

int main(int argc, char** argv)
{
    expect(argc == 2, "Usage: vst-release-probe PLUGIN_SO");
    auto* library = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
    if (!library)
    {
        std::fprintf(stderr, "%s\n", dlerror());
        return 1;
    }
    const auto create = reinterpret_cast<AEffect* (*)(audioMasterCallback)>(dlsym(library, "VSTPluginMain"));
    expect(create != nullptr, "Missing VSTPluginMain");
    timeInfo.tempo = 113;
    timeInfo.flags = kVstTempoValid;

    for (const int rate : {44100, 48000, 96000})
    {
        timeInfo.sampleRate = rate;
        std::vector<unsigned char> state;
        std::vector<float> expected;
        for (int pass = 0; pass < 2; ++pass)
        {
            auto* effect = create(host);
            expect(effect && effect->magic == kEffectMagic, "Bad VST effect");
            expect(effect->numInputs == 0 && effect->numOutputs == 2 && (effect->numParams == 177 || effect->numParams == 181),
                   "Unexpected release ports or parameter count");
            const auto call = [&](int op, VstIntPtr value = 0, void* data = nullptr, float option = 0) {
                return effect->dispatcher(effect, op, 0, value, data, option);
            };
            call(effOpen);
            call(effSetSampleRate, 0, nullptr, static_cast<float>(rate));
            call(effSetBlockSize, 512);
            if (pass == 0)
            {
                effect->setParameter(effect, 5, 1);
                effect->setParameter(effect, 24, 1);
                effect->setParameter(effect, 43, 1);
                effect->setParameter(effect, 62, 1);
                effect->setParameter(effect, 129, 0.6f);
                effect->setParameter(effect, 130, 0.45f);
                effect->setParameter(effect, 139, 1);
                effect->setParameter(effect, 142, 1.0f / 92.0f);
                effect->setParameter(effect, 143, 0.63f);
                if (effect->numParams == 181)
                {
                    effect->setParameter(effect, 177, 1.0f / 92.0f); // Velocity to Warp Amount.
                    effect->setParameter(effect, 178, 0.58f);
                    effect->setParameter(effect, 179, 5.0f / 92.0f); // CC1 to Stage 1 Cutoff.
                    effect->setParameter(effect, 180, 0.7f);
                }
            }
            else expect(call(effSetChunk, state.size(), state.data()) == 1, "State recall failed");

            call(effMainsChanged, 1);
            std::array<float, 512> left{}, right{};
            float* channels[] = {left.data(), right.data()};
            constexpr std::array lengths{32, 64, 127, 128, 256, 512};
            using Clock = std::chrono::steady_clock;
            double sumNs = 0, sumFrames = 0;
            float peak = 0;
            size_t index = 0;
            for (int block = 0; block < 5000; ++block)
            {
                const int frames = lengths[block % lengths.size()];
                if (block == 0)
                    for (int note = 0; note < 8; ++note) midi(effect, 0x90, 42 + note * 3, 117, 17);
                if (block == 300) midi(effect, 0xb0, 1, 110, 15);
                if (block == 4700)
                    for (int note = 0; note < 8; ++note) midi(effect, 0x80, 42 + note * 3, 0, 20);
                const auto start = Clock::now();
                effect->processReplacing(effect, nullptr, channels, frames);
                sumNs += std::chrono::duration<double, std::nano>(Clock::now() - start).count();
                sumFrames += frames;
                for (int i = 0; i < frames; ++i, ++index)
                {
                    const float sample = left[i];
                    expect(std::isfinite(sample) && std::abs(sample) <= 1 && sample == right[i],
                           "Unexpected output sample");
                    if (block == 0 && i <= 17) expect(sample == 0, "MIDI played before its frame offset");
                    peak = std::max(peak, std::abs(sample));
                    if (pass == 0) expected.push_back(sample);
                    else expect(expected[index] == sample, "Recall render mismatch");
                }
            }
            expect(peak > 0.001f && left[lengths[4999 % lengths.size()] - 1] == 0,
                   "Missing note playback or final silence");
            void* chunk = nullptr;
            const auto length = call(effGetChunk, 0, &chunk);
            expect(length > 0 && chunk, "Missing state chunk");
            const auto* first = static_cast<const unsigned char*>(chunk);
            if (pass == 0) state.assign(first, first + length);
            else expect(static_cast<size_t>(length) == state.size() &&
                        std::equal(state.begin(), state.end(), first), "Recall chunk changed");
            std::printf("%d Hz %s: %.2f ns/frame, peak %.6f, %zu frames\n", rate,
                        pass == 0 ? "original" : "recalled", sumNs / sumFrames, peak, index);
            call(effMainsChanged, 0);
            call(effClose);
        }
    }
    dlclose(library);
    std::puts("PASS: VST2 playback, varied callback sizes, byte-exact chunk and sample-exact render recall");
}
