#pragma once
#include "disc_sync_data.hpp"
#include <algorithm>
#include <memory>
#include <vector>
#include <stdexcept>
namespace sr {
// Periodic, analog-derived electrical HSYNC. Precompute the sampled levels once
// so the 24 MHz scheduler does not perform analog math or binary searches. The
// source uses exact NTSC field geometry and explicit separator assumptions; it
// is a plausible board model, not recovered laserdisc blanking data.
class DiscSyncWaveform {
    std::shared_ptr<const std::vector<unsigned char>> levels;
    unsigned phase;
public:
    enum Profile : unsigned { Center, Fast, Slow };
    explicit DiscSyncWaveform(unsigned profile=Center,unsigned phase_ticks=0):phase(phase_ticks%disc_sync_data::period) {
        auto table=std::make_shared<std::vector<unsigned char>>(disc_sync_data::period,1);
        auto fill=[&](const auto &edges) {
            if(edges.size()%2) throw std::logic_error("Unpaired disc sync edges");
            for(std::size_t n=0;n<edges.size();n+=2)
                std::fill(table->begin()+edges[n],table->begin()+edges[n+1],0);
        };
        if(profile==Center) fill(disc_sync_data::center);
        else if(profile==Fast) fill(disc_sync_data::fast);
        else if(profile==Slow) fill(disc_sync_data::slow);
        else throw std::invalid_argument("Unknown analog disc-sync profile");
        levels=std::move(table);
    }
    bool operator()(std::uint64_t tick) const {
        return (*levels)[(tick+disc_sync_data::period-phase)%disc_sync_data::period]!=0;
    }
};
} // namespace sr
