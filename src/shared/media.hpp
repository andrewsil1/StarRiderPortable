#pragma once
#include "build_config.hpp"
#include "host.hpp"
#include "audio_output.hpp"
#include <array>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>
#include "disc_audio.hpp"
#include "rf_bundle.hpp"
#include "rf_indexed.hpp"
class Media : public sr::host::VideoSource {
    struct Impl;
    std::unique_ptr<Impl> p;

  public:

#if SR_DIAGNOSTICS
    using OutputStats = sr::host::AudioOutputStats;

#endif
    struct IndexedRf {};
    Media(const std::filesystem::path& file, IndexedRf, unsigned channels=2);
    const sr::media::RfIndexed& rf_indexed() const noexcept;
    ~Media() override;
    unsigned audio_channels() const;
    // Valid until the next frame() call on this Media instance.
    const std::vector<std::uint32_t> &frame(int ordinal) override;
    std::shared_ptr<const std::vector<std::uint32_t>> frame_shared(int ordinal);
    // Optional exact next-frame hint; supersedes the previous speculative hint.
    void prefetch_frame(int ordinal) override;

#if SR_DIAGNOSTICS
    struct VideoStats {
        std::uint64_t requests = 0, hits = 0, misses = 0, decodes = 0;
        std::uint64_t speculative_decodes = 0, foreground_wait_ns = 0;
        unsigned cached_frames = 0;
    };
    VideoStats video_stats() const;

#endif
    std::vector<short> audio(int ordinal, int step,
                             const std::vector<sr::EffectsSample> &effects = {},
                             const sr::DiscAudioField &field = {});
#if SR_DIAGNOSTICS
    OutputStats output_stats() const;
#endif
};
