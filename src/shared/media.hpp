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
class Media : public sr::host::VideoSource, public sr::host::FieldAudio {
    struct Impl;
    std::unique_ptr<Impl> p;

  public:

#if SR_DIAGNOSTICS
    using OutputStats = sr::host::AudioOutputStats;

#endif
    explicit Media(const std::filesystem::path &file, bool output = true, unsigned channels = 2);
    // Inject an independently owned sound adapter, or null for decode-only.
    Media(const std::filesystem::path &file, std::unique_ptr<sr::host::AudioOutput> output, unsigned channels = 2);
    // Explicitly distinguish the RF media contract from the legacy sidecar
    // route. A stripped RF file must never fall back to another source.
    struct EmbeddedRf {};
    // V3 carries timed header/body stores. No legacy sidecar is accepted.
    struct IndexedRf {};
    Media(const std::filesystem::path& file, IndexedRf, unsigned channels=2);
    const sr::media::RfIndexed* rf_indexed() const noexcept;
    const sr::media::RfField& rf_field(unsigned source_hunk) const;
    Media(const std::filesystem::path& file, EmbeddedRf);
    ~Media() override;
    const sr::media::RfBundle* rf_bundle() const noexcept;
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
    std::vector<short> audio(int ordinal, int step, bool submit = true,
                             const std::vector<sr::EffectsSample> &effects = {},
                             const sr::DiscAudioField &field = {}) override;
    void submit(const std::vector<short>& pcm) override;
    void silence() override;
    void drain() override;
#if SR_DIAGNOSTICS
    OutputStats output_stats() const;
    std::wstring output_device() const;
#endif
};
