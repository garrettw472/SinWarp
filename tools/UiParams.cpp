#include "../src/SinWarp.cpp"

int main()
{
    SinWarp synth;
    std::puts("{\"params\":[");
    for (int i = 0; i < synth.numParams(); ++i)
    {
        const auto& param = synth.param(i);
        const char* kind = param.kind == mpc::Param::Kind::Choice ? "choice" :
                           param.kind == mpc::Param::Kind::Bool ? "bool" : "float";
        std::printf("%s{\"index\":%d,\"id\":\"%s\",\"name\":\"%s\",\"kind\":\"%s\",\"default\":%.9g,\"choices\":[",
            i ? ",\n" : "", i, param.id.c_str(), param.name.c_str(), kind, synth.getNormalised(i));
        for (size_t j = 0; j < param.choices.size(); ++j)
            std::printf("%s\"%s\"", j ? "," : "", param.choices[j].c_str());
        std::printf("],\"display\":\"%s\"}", synth.displayText(i).c_str());
    }
    std::printf("\n],\"lfoSyncCycles\":[");
    const auto& timings = sinwarp::Lfo::syncDivisions;
    for (size_t i = 0; i < timings.size(); ++i)
        std::printf("%s%.12g", i ? "," : "", timings[i].cyclesPerBar);
    std::printf("],\"programs\":[");
    for (int i = 0; i < synth.numPrograms(); ++i)
    {
        synth.setProgram(i);
        std::printf("%s{\"name\":\"%s\",\"state\":\"", i ? ",\n" : "", synth.programName(i));
        for (unsigned char byte : synth.internalSaveState()) std::printf("%02x", static_cast<unsigned>(byte));
        std::printf("\"}");
    }
    AEffect* effect = VSTPluginMain(nullptr);
    if (!effect) return 1;
    std::printf("],\"effectVersion\":%d}\n", effect->version);
    effect->dispatcher(effect, effClose, 0, 0, nullptr, 0);
}
