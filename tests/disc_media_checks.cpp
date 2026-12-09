#include "media.hpp"
#include "rf_presentation.hpp"
#include <algorithm>
#include <filesystem>
#include <iostream>
#include <stdexcept>

int main(int argc, char **argv) {
    if (argc != 2)
        return 2;
    int result = 0;
    try {
        const auto path = std::filesystem::path(argv[1]) / "video/StarRider_Indexed.mp4";
        Media dry(path, Media::IndexedRf{}), wet(path, Media::IndexedRf{});
        // Both halves of each forward interval must decode real PCM. All held,
        // gated, sought and reverse intervals remain silent, with effects intact.
        struct Request { int frame, step; bool gate, seek, audible; };
        const Request requests[] = {
            {3939, 1, true, false, true}, {3939, 0, true, false, true},
            {3940, 1, true, false, true}, {3940, 0, true, false, true},
            {3940, 0, true, false, false}, {3941, 1, true, false, true},
            {3941, 0, false, false, false}, {3941, 0, true, false, false},
            {3939, 1, true, false, true}, {3939, 0, true, true, false},
            {3939, 0, true, false, false}, {3940, 1, true, false, true},
            {3939, -1, true, false, false}, {3939, 0, true, false, false},
            {3939, 4, true, false, true}, {3939, 0, true, false, true}};
        unsigned remainder = 0;
        unsigned long long total = 0;
        for (const auto &request : requests) {
            remainder += 48000 * 1001;
            unsigned count = remainder / 60000;
            remainder %= 60000;
            total += count;
            sr::DiscAudioField field{request.gate, request.seek};
            auto plain = dry.audio(request.frame, request.step, {}, field);
            if (plain.size() != count * 2)
                throw std::runtime_error("Real media field sample length");
            const bool audible = std::any_of(plain.begin(), plain.end(), [](short v) { return v != 0; });
            if (audible != request.audible)
                throw std::runtime_error("Real PCM transport gate/command-free field mismatch");
            std::vector<sr::EffectsSample> effects(count, {.125f,.125f,-.0625f,-.0625f});
            auto mixed = wet.audio(request.frame, request.step, effects, field);
            for (size_t n = 0; n < plain.size(); ++n)
                if (mixed[n] != std::clamp(int(plain[n]) + 1024, -32768, 32767))
                    throw std::runtime_error("Disc transport muted or changed independent effects");
        }
        if (dry.output_stats().rendered_samples != total)
            throw std::runtime_error("Disc rendered sample accounting");
        // The fifth physical pin-clock field has only 4003 completed samples
        // cumulatively, versus the old nominal cadence's 4004. Keep the exact
        // block sizes and independent effects without padding future audio.
        Media physical(path,Media::IndexedRf{});
        std::uint64_t completed=0;
        for(unsigned field=1;field<=30;++field) {
            const auto target=((std::uint64_t(field)*400400)/12)*48000/2000000;
            const auto count=unsigned(target-completed);completed=target;
            std::vector<sr::EffectsSample> effects(count,{.125f,.125f,-.0625f,-.0625f});
            auto mixed=physical.audio(3939,0,effects,{false,false,count});
            if(mixed.size()!=count*2 || !std::all_of(mixed.begin(),mixed.end(),[](short x){return x==1024;}))
                throw std::runtime_error("Physical-field media/effects integration interval mismatch");
        }
        if(completed!=24024 || physical.output_stats().rendered_samples!=completed)
            throw std::runtime_error("Physical-field cumulative media accounting");

        sr::RfPresentation matched({sr::DeinterlaceMode::matched_weave,0.f,true});
        sr::DisplayLayers layers;
        matched.update(layers,dry,{2,3939,170,true,true},{});
        matched.update(layers,dry,{3,3939,180,true,true},{});
        if(!layers.disc_source || layers.rf_rolling || layers.rf_light_gain!=std::array{1.f,1.f} ||
           layers.rf_pair->field[0].pan!=180 || layers.rf_pair->field[1].pan!=180)
            throw std::runtime_error("Matched weave changed with rolling-only options");

        sr::RfPresentation rolling({sr::DeinterlaceMode::rolling_weave,0.25f,true});
        rolling.prime_startup(dry,{{{2,3939,170,true,true},{3,3939,180,true,true},{4,3939,170,true,true}}});
        layers={};
        rolling.update(layers,dry,{4,3939,170,true,true},{});
        if(!layers.rf_rolling || !layers.rf_rolling_sources[0] || !layers.rf_rolling_sources[1] ||
           layers.rf_light_gain!=std::array{1.f,0.25f} || layers.rf_pair->field[1].pan!=180)
            throw std::runtime_error("Startup priming lost rolling weave options or scan geometry");
        for(unsigned epoch=5;epoch<=9;++epoch) {
            layers={};
            rolling.update(layers,dry,{epoch,3939,epoch%2 ? 180u : 170u,true,true},{});
        }
        if(layers.rf_light_gain!=std::array{1.f,1.f})
            throw std::runtime_error("Adaptive fade did not restore retained-field brightness");
    } catch (const std::exception &e) {
        std::cerr << e.what() << '\n';
        result = 1;
    }
    return result;
}
