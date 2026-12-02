#pragma once

#include "disc_audio.hpp"
#include <array>
#include <cstdint>
#include <filesystem>
#include <vector>

namespace sr::media {
// Shape and limits of the qualified RF asset, not a general NTSC limit.
inline constexpr int canonical_rf_picture_count = 31'962;
inline constexpr unsigned canonical_rf_field_count = canonical_rf_picture_count * fields_per_picture;
inline constexpr unsigned receiver_sram_bytes = 128;
inline constexpr unsigned max_rf_metadata_sample_bytes = 4096;
// A field lasts 166,833,333 1/3 receiver ticks (100 ps each). The first
// integer outside that field is therefore 166,833,334.
inline constexpr unsigned rf_store_tick_limit = 166'833'334;

struct ManchesterField {
    std::array<std::uint8_t, receiver_sram_bytes> bytes{};
    std::uint8_t length = 0;
    std::vector<std::uint32_t> write_ticks; // Relative to field publication; empty for legacy v1.
};

struct RfBundle {
    // Use the corrected capture at native size. Resizing or blending the
    // interleaved lines here could mix pictures captured a field apart.
    static constexpr int width = 720;
    static constexpr int height = 524;
    // A slice may start at any source ordinal. Only a full bundle should be
    // passed to the game; the probe intentionally works with excerpts.
    int first_picture = 0;
    std::int64_t startup_bytes_read = 0; // Qualification counter, not recorded media state.
    std::vector<std::int64_t> video_index; // 100 ns units, same as VideoDecoder.
    std::vector<ManchesterField> fields;   // Two fields per indexed picture.
};

RfBundle read_rf_bundle(const std::filesystem::path& file);
}
