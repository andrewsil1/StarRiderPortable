#pragma once
#include <cstdint>
#include <filesystem>
#include <iosfwd>
#include <memory>
#include <vector>

namespace sr::media {
void write_ffmpeg_notice(std::ostream& output);

// Independent decoder instances: video worker and emulation/audio thread never
// share libavformat/libavcodec state. All times are in 100 ns index units.
class VideoDecoder {
    struct Impl;
    std::unique_ptr<Impl> p;
  public:
    explicit VideoDecoder(const std::filesystem::path& file, int width, int height);
    ~VideoDecoder();
    const std::vector<std::uint32_t>& decode(std::int64_t target);
    // Last consumed stream timestamp, unchanged by a cached predecessor lookup.
    std::int64_t timestamp() const;
    void seek(std::int64_t target);
};
class AudioDecoder {
    struct Impl;
    std::unique_ptr<Impl> p;
  public:
    explicit AudioDecoder(const std::filesystem::path& file);
    ~AudioDecoder();
    void seek(std::int64_t sample); // 48 kHz output timeline; resets resampler history.
    bool next(std::vector<short>& stereo, std::int64_t& first_sample);
};
} // namespace sr::media
