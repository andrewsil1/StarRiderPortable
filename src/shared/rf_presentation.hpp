#pragma once
#include "core.hpp"
#include "display_layers.hpp"
#include "media.hpp"
#include "rf_bundle.hpp"
#include "cabinet_controls.hpp"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string_view>

namespace sr {
constexpr std::string_view rf_replay_magic{"SRRF1"}, rf_full_replay_magic{"SRRF2"};
// Each field takes five bytes: a little-endian button mask and three axes.
// SRRF1 predates the full cabinet map, so its Coin/Start positions differ.
// SRRF2 also saves 0xff for an axis driven by the keyboard ramp.
using RfInputRecord = std::array<unsigned char,5>;
namespace replay_layout {
constexpr unsigned steering_slot = 2, throttle_slot = 3, brake_slot = 4;
constexpr unsigned version_slot = 4;
constexpr unsigned axis_uses_keyboard = 0xff;
constexpr unsigned turbo = 1u << 4;
constexpr unsigned v2_start = 1u << 5, v2_second_start = 1u << 6, v2_coin = 1u << 7;
constexpr unsigned v2_test = 1u << 8, v2_advance = 1u << 9, v2_reset = 1u << 10;
constexpr unsigned v1_start = 1u << 6, v1_coin = 1u << 8, v1_advance = 1u << 10;
constexpr unsigned v2_mask = (v2_reset << 1) - 1;
constexpr unsigned v1_mask = turbo | v1_start | v1_coin | v1_advance;
}

inline bool rf_replay_header(const std::vector<unsigned char>& bytes,std::string_view magic) {
    return bytes.size()>magic.size() && (bytes.size()-magic.size())%RfInputRecord{}.size()==0 &&
        std::equal(magic.begin(),magic.end(),bytes.begin());
}

inline sr::Input rf_replay_input(const std::vector<unsigned char>& bytes,unsigned field) {
    using namespace replay_layout;
    const auto i=rf_replay_magic.size()+std::size_t(field)*RfInputRecord{}.size();
    if(i+4>=bytes.size())throw std::runtime_error("RF replay exhausted");
    const unsigned mask=bytes[i]|(unsigned(bytes[i+1])<<8);
    sr::Input input{};
    const bool full = bytes[version_slot]=='2';
    if(full) {
        if(mask&~v2_mask)throw std::runtime_error("Invalid SRRF2 buttons");
        input={bool(mask&1),bool(mask&2),bool(mask&4),bool(mask&8),bool(mask&turbo),
               bool(mask&v2_start),bool(mask&v2_second_start),bool(mask&v2_coin),bool(mask&v2_test),bool(mask&v2_advance),bool(mask&v2_reset)};
    } else {
        if(mask&~v1_mask)throw std::runtime_error("Invalid SRRF1 buttons");
        input.turbo=bool(mask&turbo);input.coin=bool(mask&v1_coin);
        input.start1=bool(mask&v1_start);input.advance=bool(mask&v1_advance);
    }
    const auto axis=[&](unsigned slot,int maximum) -> int {
        const auto value=bytes[i+slot];
        if(full && value==axis_uses_keyboard)return -1;
        if(int(value)>maximum)throw std::runtime_error("RF replay axis exceeds range");
        return int(value);
    };
    input.steering_position=axis(steering_slot,cabinet::steering_max);
    input.throttle_position=axis(throttle_slot,cabinet::throttle_max);
    input.brake_position=axis(brake_slot,cabinet::brake_max);
    return input;
}

inline RfInputRecord rf_input_record(const Input& in) {
    using namespace replay_layout;
    const unsigned mask=unsigned(in.left)|unsigned(in.right)<<1|unsigned(in.up)<<2|unsigned(in.down)<<3|
        (in.turbo?turbo:0u)|(in.start1?v2_start:0u)|(in.start2?v2_second_start:0u)|(in.coin?v2_coin:0u)|
        (in.test?v2_test:0u)|(in.advance?v2_advance:0u)|(in.reset?v2_reset:0u);
    const auto axis=[](int value,int maximum) -> unsigned char {
        if(value< -1 || value>maximum)throw std::runtime_error("Cannot record out-of-range RF axis");
        return value<0 ? axis_uses_keyboard : static_cast<unsigned char>(value);
    };
    return {static_cast<unsigned char>(mask),static_cast<unsigned char>(mask>>8),
        axis(in.steering_position,cabinet::steering_max),axis(in.throttle_position,cabinet::throttle_max),axis(in.brake_position,cabinet::brake_max)};
}

inline std::vector<unsigned char> read_rf_replay(const std::filesystem::path& path) {
    if(path.empty())return {};
    std::ifstream file(path,std::ios::binary);
    if(!file)throw std::runtime_error("Cannot open RF replay");
    std::vector<unsigned char> bytes{std::istreambuf_iterator<char>(file),{}};
    if(!rf_replay_header(bytes,rf_replay_magic) && !rf_replay_header(bytes,rf_full_replay_magic))
        throw std::runtime_error("Invalid RF replay header or length");
    return bytes;
}

class RfRecorder {
    std::ofstream stream;
    unsigned next=0;
public:
    explicit RfRecorder(const std::filesystem::path& path) {
        if(path.empty())return;
        if(std::filesystem::exists(path))throw std::runtime_error("Not overwriting existing RF recording");
        stream.open(path,std::ios::binary);
        stream.write(rf_full_replay_magic.data(),rf_full_replay_magic.size());
        if(!stream)throw std::runtime_error("Cannot start RF input recording");
    }
    explicit operator bool() const {return stream.is_open();}
    void append(unsigned field,const RfInputRecord& r) {
        if(field!=next++)throw std::runtime_error("RF recording skipped an input field");
        stream.write(reinterpret_cast<const char*>(r.data()),r.size());
        if(!stream)throw std::runtime_error("Cannot write RF input recording");
    }
    void finish() {
        if(!stream.is_open())return;
        stream.close();
        if(!stream)throw std::runtime_error("Cannot finish RF input recording");
    }
};

inline void load_indexed_rf(const Media& media) {
    const auto& index=*media.rf_indexed();
    if(index.first_picture!=0 || index.fields.size()!=media::canonical_rf_field_count)
        throw std::runtime_error("RF playback expects the full indexed disc");
    sr::media::RfBundle bundle;
    bundle.video_index=index.video_index;
    bundle.fields.resize(index.fields.size());
    for(const auto& field:index.fields) {
        auto& target=bundle.fields.at(field.hunk);
        for(const auto* group:{&field.header,&field.body}) {
            unsigned slot=0;
            for(const auto& byte:*group) {
                if(byte.relative_slot!=slot++ || target.length>=target.bytes.size())
                    throw std::runtime_error("Invalid RF SRAM write order");
                target.bytes[target.length++]=byte.byte;
                target.write_ticks.push_back(byte.tick);
            }
        }
    }
    sr::load_rf_disc_data(bundle);
}

// This state belongs to the preparation stage, not the board or graphics
// worker. Queued display layers keep both the pixels and their scan-time pan.
class RfPresentation {
    sr::RfScannedField first_rf;
    sr::RfDisplayPair rf_pair;
    bool rolling=false;
    float old_field_gain=1.f;
    decltype(sr::DisplayLayers::rf_rolling_sources) rolling_sources{};
    std::array<int,2> rolling_picture{-1,-1};
    std::optional<std::uint64_t> rolling_epoch;
    bool adaptive_fade=false;
    unsigned steady_fields=0;
    static constexpr unsigned fade_settle_fields=4, fade_ramp_fields=2;
    bool observe_fade=false;
    int picture_rf=-1;
    std::shared_ptr<const std::vector<std::uint32_t>> source_rf;
public:
    RfPresentation() {
        if(const auto* fade_option=std::getenv("SR_EXPERIMENT_RF_ROLLING_GAIN")) {
            rolling=true;
            char* end=nullptr;
            old_field_gain=std::strtof(fade_option,&end);
            if(end==fade_option || *end || !std::isfinite(old_field_gain) ||
               old_field_gain<0.f || old_field_gain>1.f)
                throw std::runtime_error("RF rolling gain must be between 0 and 1");
        }
        adaptive_fade=rolling && std::getenv("SR_EXPERIMENT_RF_ADAPTIVE_FADE");
        observe_fade=adaptive_fade && std::getenv("SR_EXPERIMENT_RF_FADE_READBACK");
    }

    void prime_startup(Media& media,const std::array<RfScannedField,3>& scans) {
        // Resume from adjacent scan history rather than the intermittent
        // previews shown during accelerated boot. The caller draws scans[2].
        *this=RfPresentation{};
        DisplayLayers unused;
        update(unused,media,scans[0],{},0);
        update(unused,media,scans[1],{},0);
    }

    // The board has already scanned this field. Standard weave waits for
    // consecutive A/B fields of the same picture and keeps the last good
    // pair on a mismatch. Both parities of that picture use the latest
    // scanned road geometry. Rolling weave refreshes one parity at a time
    // and can fade the retained field.
    void update(DisplayLayers& layers,Media& media,const RfScannedField& f,
                const VideoRequest& request,unsigned ordinal) {
        if(rolling) {
            // A lost video interval must not leave the last picture
            // glowing after recovery. Never touch transport or SRAM.
            if(!f.valid || (rolling_epoch && *rolling_epoch+1!=f.epoch)) {
                rf_pair={};rolling_sources={};rolling_picture={-1,-1};
            }
            rolling_epoch=f.valid?std::optional<std::uint64_t>{f.epoch}:std::nullopt;
            if(!f.valid)steady_fields=0;
            if(f.valid) {
                const unsigned p=f.epoch&1;
                if(adaptive_fade) {
                    const auto& previous=rf_pair.field[p];
                    // Compare each parity with its own geometry. An A/B
                    // difference that's already present in the held image
                    // doesn't mean the picture has started moving again.
                    const bool steady=rolling_picture[p]==f.picture &&
                        rolling_picture[p^1]==f.picture &&
                        previous.pan==f.pan && previous.expand==f.expand;
                    steady_fields=steady?std::min(steady_fields+1,fade_settle_fields+fade_ramp_fields):0;
                }
                if(rolling_picture[p]!=f.picture) {
                    rolling_sources[p]=rolling_picture[p^1]==f.picture?
                        rolling_sources[p^1]:media.frame_shared(f.picture);
                    if(rolling_sources[p]->size()!=std::size_t(media::RfBundle::width)*media::RfBundle::height)
                        throw std::runtime_error("RF picture has wrong dimensions");
                    rolling_picture[p]=f.picture;
                }
                rf_pair.field[p]={f.pan,f.expand,true};
                picture_rf=f.picture;
            } else picture_rf=-1;
        } else if(!f.valid) {
            first_rf={};rf_pair={};picture_rf=-1;source_rf.reset();
        } else if(!(f.epoch&1)) {
            first_rf=f;
        } else {
            if(first_rf.valid && first_rf.epoch+1==f.epoch && first_rf.picture==f.picture) {
                rf_pair.field[0]={first_rf.pan,first_rf.expand,true};
                rf_pair.field[1]={f.pan,f.expand,true};
                if(picture_rf!=f.picture || !source_rf) {
                    source_rf=media.frame_shared(f.picture);
                    if(source_rf->size()!=std::size_t(media::RfBundle::width)*media::RfBundle::height)
                        throw std::runtime_error("RF picture has wrong dimensions");
                    picture_rf=f.picture;
                }
            }
            first_rf={};
        }
        layers.rf_pair=rf_pair;
        layers.disc_source=source_rf;
        // Update the display copy without changing captured pair state.
        if(!rolling && f.valid && source_rf) {
            for(auto& field : layers.rf_pair->field) {
                field.pan=f.pan;
                field.expand=f.expand;
            }
        }
        if(rolling) {
            layers.rf_rolling=true;
            layers.rf_rolling_sources=rolling_sources;
            if(f.valid) {
                auto gain=old_field_gain;
                if(adaptive_fade && steady_fields>fade_settle_fields)
                    gain+=(1.f-gain)*float(steady_fields-fade_settle_fields)/float(fade_ramp_fields);
                layers.rf_light_gain[(f.epoch&1)^1]=gain;
                if(observe_fade)std::cout<<"RF_FADE_FIELD "<<ordinal
                    <<' '<<f.picture<<' '<<(f.epoch&1)<<' '<<f.pan<<' '<<f.expand
                    <<' '<<steady_fields<<' '<<gain<<std::endl;
            }
        }
        layers.disc_full_gpu=true;
        // The current pair always has priority over a transport hint.
        if(request.step && request.frame!=picture_rf)media.prefetch_frame(request.frame);
    }
};
}
