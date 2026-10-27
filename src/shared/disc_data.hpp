#pragma once
#include "build_config.hpp"
#include <functional>
#include "state_archive.hpp"
#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <stdexcept>
#include <vector>

namespace sr {
// Version 1 sidecar: 96-byte header, then 42 top-row and 42 bottom-row
// bytes per presentation ordinal. Invalid packets are intentionally retained.
std::vector<std::uint8_t> load_disc_packets(const std::filesystem::path &sidecar,
                                          const std::filesystem::path &video);

// Explicit, process-local ownership of validated immutable assets. Reusing this
// object resets a board from these exact bytes; it does not trust files that may
// subsequently change, or cache validation globally by pathname/timestamp.
class VerifiedDiscData {
    std::vector<std::uint8_t> packets_;
    std::array<std::uint8_t,96> identity_{};
public:
    VerifiedDiscData(const std::filesystem::path& sidecar,const std::filesystem::path& video);
    const auto& packets() const {return packets_;}
    const auto& identity() const {return identity_;}
};

// VGG sheet 5 abstraction: decoded bytes enter U23, then the 6810 RAM.
// The address counter is reset before the top-field picture-number window;
// it continues through top and bottom payloads. Reads never acquire data.
// Acquisition phase and row-parity interpretation are capture-derived estimates,
// not measured decoder strobes.
class DiscData {
    SR_DIAGNOSTIC(std::function<void(unsigned,unsigned)> publication_observer;)
    std::vector<std::uint8_t> packets;
    std::array<std::uint8_t,128> memory{};
    std::array<std::uint8_t,3> line_bytes{};
    unsigned previous_count=~0u, previous_field=~0u;
    unsigned elapsed=0, pending=3, address=0;
    int phase_ticks=0;
    int ordinal_offset=0;
    bool swap_parities=false;
    // 2 us/bit; first data-cell center is estimated at 13 us from the
    // effective line edge. Sampling, byte latch and RAM pipeline give these
    // rounded completion times. Diagnostics bracket this sub-line uncertainty.
    static constexpr std::array<unsigned,3> byte_ticks{28*24,44*24,60*24};
public:
#if SR_DIAGNOSTICS
    void observe_publication(std::function<void(unsigned,unsigned)> observer) {publication_observer=std::move(observer);}
#endif
    void checkpoint(StateArchive& a) {a(memory,line_bytes,previous_count,previous_field,elapsed,pending,address,phase_ticks,ordinal_offset,swap_parities);}
    void identity(StateArchive& a) {a(packets);}
    void load(std::vector<std::uint8_t> data) {
        if(data.empty() || data.size()%84) throw std::runtime_error("Disc data requires 84-byte frame records");
        packets=std::move(data); reset();
    }
    void clear() {packets.clear();reset();}
    void reset() {
        SR_DIAGNOSTIC(publication_observer={};)
        memory.fill(0); previous_count=previous_field=~0u;
        elapsed=0;pending=3;address=0;phase_ticks=0;ordinal_offset=0;swap_parities=false;
    }
    bool loaded() const {return !packets.empty();}
    unsigned frames() const {return unsigned(packets.size()/84);}
    std::uint8_t read(unsigned offset) const {return memory[offset&127];}
    void phase(int ticks) {
        if(ticks < -24*20 || ticks > 24*3) throw std::invalid_argument("Disc byte phase outside diagnostic bounds");
        phase_ticks=ticks;
    }
    void mapping(int offset,bool swap) {
        if(offset < -1 || offset > 1) throw std::invalid_argument("Disc ordinal offset outside diagnostic bounds");
        ordinal_offset=offset;swap_parities=swap;
    }
    unsigned service_ticks() const {
        return pending==3?~0u:std::max(1u,unsigned(int(byte_ticks[pending])+phase_ticks)-elapsed);
    }
    // Service alongside the raster even while the CPU clock is inhibited.
    // The caller stops at raster edges and byte deadlines before CPU bus access.
    void advance(unsigned ticks,unsigned count,unsigned field,int ordinal) {
        if(!loaded()) return;
        if(count!=previous_count || field!=previous_field) {
            previous_count=count;previous_field=field;elapsed=0;pending=3;
            // No authored input exists outside the captured extent. Retain RAM
            // rather than inventing a packet from the first/last valid frame.
            // The media frontend separately rejects out-of-range requests.
            if(ordinal<0 || unsigned(ordinal)>=frames())return;
            const auto frame=unsigned(ordinal);
            if(field && count==11) {
                // Missing line-18 VBI: retain the existing zero-based ordinal
                // convention, but publish it only in the top-field window.
                const auto bcd=[](unsigned n){return std::uint8_t((n/10)*16+n%10);};
                line_bytes={std::uint8_t(0xf8|(frame/10000)),bcd(frame/100%100),bcd(frame%100)};
                address=0;pending=0;
            } else if(count>=241 && count<=254) {
                const unsigned row=count-241, parity=field?0:1;
                address=3+parity*42+row*3;
                const auto source=unsigned(std::clamp(ordinal+ordinal_offset,0,int(frames())-1));
                std::copy_n(packets.begin()+std::size_t(source)*84+(parity^unsigned(swap_parities))*42+row*3,3,line_bytes.begin());
                pending=0;
            }
        } else elapsed+=ticks;
        while(pending<3 && elapsed>=unsigned(int(byte_ticks[pending])+phase_ticks)) {
            memory[address+pending]=line_bytes[pending];
            SR_DIAGNOSTIC(if(publication_observer)publication_observer(address+pending,line_bytes[pending]);)
            ++pending;
        }
    }
};
} // namespace sr
