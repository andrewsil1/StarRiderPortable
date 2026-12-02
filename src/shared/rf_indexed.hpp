#pragma once
#include <array>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>
namespace sr::media {
struct RfStore { std::uint32_t tick; std::uint8_t relative_slot,byte; };
struct RfField {
    std::uint32_t hunk;
    std::array<std::uint8_t,16> avld;
    std::vector<RfStore> header,body;
};
struct RfIndexed {
    int first_picture;
    std::int64_t audio_samples; // Logical AAC duration; excludes codec frame padding.
    std::vector<std::int64_t> video_index;
    std::vector<RfField> fields;
    std::uint64_t digest;
    std::uint64_t metadata_bytes;
};
RfIndexed read_rf_indexed(const std::filesystem::path& file);
}
