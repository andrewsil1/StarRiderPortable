#include "media.hpp"
#include <algorithm>
#include <filesystem>
#include <iostream>
#include <stdexcept>

namespace {
struct CapturedOutput {
    std::vector<short> samples;
    bool drained=false, silenced=false;
};
class CaptureOutput final : public sr::host::AudioOutput {
    CapturedOutput& captured;
    unsigned layout;
  public:
    explicit CaptureOutput(CapturedOutput& state,unsigned channels=2):captured(state),layout(channels){}
    unsigned channels() const override {return layout;}
    void submit(std::span<const short> samples) override {
        captured.samples.assign(samples.begin(),samples.end());
    }
    void drain() override {captured.drained=true;}
    void silence() override {captured.silenced=true;}
#if SR_DIAGNOSTICS
    sr::host::AudioOutputStats stats() const override {return {};}
    std::wstring device_name() const override {return L"Capture output";}
#endif
};
}

int main(int argc, char **argv) {
    if (argc != 2)
        return 2;
    int result = 0;
    try {
        const auto path = std::filesystem::path(argv[1]) / "video/StarRider_H264.mp4";
        Media dry(path, false), wet(path, false), reference(path, false);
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
        unsigned index = 0;
        std::vector<short> whole_frame;
        size_t whole_offset = 0;
        for (const auto &request : requests) {
            remainder += 48000 * 1001;
            unsigned count = remainder / 60000;
            remainder %= 60000;
            total += count;
            sr::DiscAudioField field{true, request.gate, request.seek};
            auto plain = dry.audio(request.frame, request.step, false, {}, field);
            if (plain.size() != count * 2)
                throw std::runtime_error("Real media field sample length");
            const bool audible = std::any_of(plain.begin(), plain.end(), [](short v) { return v != 0; });
            if (audible != request.audible)
                throw std::runtime_error("Real PCM transport gate/command-free field mismatch");
            if (index < 4) {
                if (index % 2 == 0) {
                    whole_frame = reference.audio(request.frame, 1, false);
                    whole_offset = 0;
                }
                if (whole_offset + plain.size() > whole_frame.size() ||
                    !std::equal(plain.begin(), plain.end(), whole_frame.begin() + whole_offset))
                    throw std::runtime_error("Split fields changed continuous source-frame PCM");
                whole_offset += plain.size();
                if (index % 2 && whole_offset != whole_frame.size())
                    throw std::runtime_error("Two fields must exhaust exactly one source-frame block");
            }
            std::vector<sr::EffectsSample> effects(count, {.125f,.125f,-.0625f,-.0625f});
            auto mixed = wet.audio(request.frame, request.step, false, effects, field);
            for (size_t n = 0; n < plain.size(); ++n)
                if (mixed[n] != std::clamp(int(plain[n]) + 1024, -32768, 32767))
                    throw std::runtime_error("Disc transport muted or changed independent effects");
            ++index;
        }
        if (dry.output_stats().rendered_samples != total)
            throw std::runtime_error("Disc rendered sample accounting");
        // The fifth physical pin-clock field has only 4003 completed samples
        // cumulatively, versus the old nominal cadence's 4004. Keep the exact
        // block sizes and independent effects without padding future audio.
        Media physical(path,false);
        std::uint64_t completed=0;
        for(unsigned field=1;field<=30;++field) {
            const auto target=((std::uint64_t(field)*400400)/12)*48000/2000000;
            const auto count=unsigned(target-completed);completed=target;
            std::vector<sr::EffectsSample> effects(count,{.125f,.125f,-.0625f,-.0625f});
            auto mixed=physical.audio(3939,0,false,effects,{true,false,false,count});
            if(mixed.size()!=count*2 || !std::all_of(mixed.begin(),mixed.end(),[](short x){return x==1024;}))
                throw std::runtime_error("Physical-field media/effects integration interval mismatch");
        }
        if(completed!=24024 || physical.output_stats().rendered_samples!=completed)
            throw std::runtime_error("Physical-field cumulative media accounting");
        CapturedOutput captured;
        Media injected(path,std::make_unique<CaptureOutput>(captured));
        const auto block=injected.audio(3939,1,true);
        if(captured.samples!=block || block.empty())
            throw std::runtime_error("Injected audio adapter did not receive owned PCM");
        const auto retained=captured.samples;
        auto prepared=injected.audio(3940,1,false);
        if(captured.samples!=retained)
            throw std::runtime_error("Decode-only call submitted device PCM");
        const auto rendered=injected.output_stats().rendered_samples;
        injected.submit(prepared);
        if(captured.samples!=prepared || injected.output_stats().rendered_samples!=rendered)
            throw std::runtime_error("Prepared PCM submission decoded or changed the block");
        const auto submitted=captured.samples;
        std::fill(prepared.begin(),prepared.end(),short(0));
        if(captured.samples!=submitted)
            throw std::runtime_error("Output retained borrowed preparation storage");
        injected.drain();injected.silence();
        if(!captured.drained || !captured.silenced)
            throw std::runtime_error("Injected audio lifecycle not forwarded");
        CapturedOutput quad_capture;
        Media quad(path,std::make_unique<CaptureOutput>(quad_capture,4)), quad_dry(path,false,4);
        Media stereo_dry(path,false);
        // Exercise the actual media path, including muted transport, independent
        // front/rear effects, quad interleave and asymmetric clipping.
        for (const auto& request : requests) {
            const sr::DiscAudioField field{true,request.gate,request.seek,801};
            const auto plain=stereo_dry.audio(request.frame,request.step,false,{},field);
            const auto clean=quad_dry.audio(request.frame,request.step,false,{},field);
            std::vector<sr::EffectsSample> effects(801);
            for (unsigned n=0;n<801;++n)
                effects[n] = n<200 ? sr::EffectsSample{0,.125f,-.0625f,0} :
                    n<400 ? sr::EffectsSample{.125f,0,0,.0625f} : sr::EffectsSample{2,-2,-2,2};
            const auto mixed=quad.audio(request.frame,request.step,true,effects,field);
            if(mixed.size()!=801*4 || quad_capture.samples!=mixed)
                throw std::runtime_error("Quad block size or device submission mismatch");
            for(unsigned n=0;n<801;++n) for(unsigned c=0;c<4;++c) {
                if(clean[n*4+c]!=plain[n*2+c%2])
                    throw std::runtime_error("Disc stereo separation or quad duplication changed");
                const int delta=int(effects[n][c]*32768.f);
                if(mixed[n*4+c]!=std::clamp(int(plain[n*2+c%2])+delta,-32768,32767))
                    throw std::runtime_error("Quad front/rear isolation, channel order or clipping mismatch");
            }
        }
        if(quad.output_stats().rendered_samples!=std::size(requests)*801)
            throw std::runtime_error("Quad frame accounting counted channels as frames");
        std::cout << "Real media field audio, independent effects and injected output checks passed\n";
    } catch (const std::exception &e) {
        std::cerr << e.what() << '\n';
        result = 1;
    }
    return result;
}
