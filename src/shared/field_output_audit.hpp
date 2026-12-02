#pragma once
#include "field_pipeline.hpp"
#if SR_DIAGNOSTICS
#include <bit>
#include <fstream>
#include <sstream>
#include <span>

namespace sr {
// Correctness evidence for the existing Debug replay/metrics path only. Warmup
// observes sound before workers start; core then owns sound/hash state. Output
// owns its separate mixed-PCM/hash vectors. Save only after both workers join.
class FieldOutputAudit {
    static constexpr std::uint64_t seed=14695981039346656037ull;
    std::uint64_t sound_hash=seed,sound_samples=0,mixed_hash=seed,mixed_samples=0;
    unsigned last_field=0;
    std::vector<std::string> states,presentations;
    static void hash(std::uint64_t& value,std::uint32_t word) {
        for(unsigned shift=0;shift<32;shift+=8){value^=(word>>shift)&255;value*=1099511628211ull;}
    }
public:
    void observe_sound(std::span<const sr::EffectsSample> effects) {
        sound_samples+=effects.size();
        for(const auto& sample:effects)for(float channel:sample)hash(sound_hash,std::bit_cast<std::uint32_t>(channel));
    }
    std::string core(unsigned field,const PreparedField& prepared) {
        last_field=field;
        observe_sound(prepared.effects);
        if(field%500)return {};
        std::uint64_t ram=seed,image=seed;
        for(unsigned address=0xa000;address<0xc000;++address)hash(ram,read_memory(address));
        std::vector<std::uint32_t> screen,black(640*480,0xff000000u);
        prepared.overlay.composite(screen,black);for(auto pixel:screen)hash(image,pixel);
        const auto& r=prepared.request;
        std::ostringstream line;
        line<<field<<','<<r.frame<<','<<r.step<<','<<r.displacement<<','<<r.expanded<<','<<program_counter()
            <<','<<ram<<','<<image<<','<<sound_hash<<','<<sound_samples<<'\n';
        return line.str();
    }
    void output(unsigned field,const VideoRequest& request,std::span<const std::uint32_t> pixels,
                std::span<const short> pcm,std::string checkpoint,unsigned channels=2) {
        for(short sample:pcm)hash(mixed_hash,std::uint16_t(sample));
        mixed_samples+=pcm.size()/channels;
        if(!checkpoint.empty())states.push_back(std::move(checkpoint));
        if(field%500)return;
        std::uint64_t image=seed;for(auto pixel:pixels)hash(image,pixel);
        std::ostringstream line;
        line<<field<<','<<request.frame<<','<<request.step<<','<<image<<','<<mixed_hash<<','<<mixed_samples<<'\n';
        presentations.push_back(line.str());
    }
    void save(const std::filesystem::path& prefix) const {
        auto state_path=prefix,picture_path=prefix,execution_path=prefix;
        state_path+=".state.csv";picture_path+=".presentation.csv";execution_path+=".execution.csv";
        std::ofstream state(state_path),picture(picture_path),execution(execution_path);
        for(const auto& line:states)state<<line;
        for(const auto& line:presentations)picture<<line;
        execution<<last_field<<','<<sound_samples<<','<<mixed_samples<<'\n';
        if(!state || !picture || !execution)throw std::runtime_error("Cannot write field-output audit");
    }
    void require_last(unsigned expected) const {
        if(last_field!=expected)throw std::runtime_error("Core advanced beyond the requested presentation limit");
    }
};
} // namespace sr
#endif
