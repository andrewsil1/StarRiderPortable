#include "media.hpp"
#include "video_prefetch.hpp"
#include "decoder_ffmpeg.hpp"
#include "sound_mix.hpp"
#include "timing.hpp"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <stdexcept>
namespace {
constexpr unsigned disc_pcm_channels = 2;
// A legacy picture at 29.97 Hz holds at most 1602 48 kHz samples.
constexpr unsigned max_picture_audio_samples = 1602;
// The transport cache keeps earlier PCM for small backsteps. The codec has
// its own preroll on seek, which is separate from this cache allowance.
constexpr int pcm_cache_history_samples = 4096;
}
struct Media::Impl {
    std::unique_ptr<const sr::media::RfBundle> rf;
    std::unique_ptr<const sr::media::RfIndexed> indexed;
    std::vector<std::int64_t> timestamps;
    sr_video::Prefetch video_worker;
    sr::media::AudioDecoder sound;
    std::unique_ptr<sr::host::AudioOutput> output;
    unsigned channels;
    std::vector<short> pcm;
    std::int64_t pcm_base = 0;
    sr::DiscAudioCadence audio_cadence;
    sr::DiscSampleClock sample_clock;
    SR_DIAGNOSTIC(std::uint64_t clipped_samples=0, rendered_samples=0;)
    Impl(const std::filesystem::path& file, std::unique_ptr<sr::host::AudioOutput> device,
         unsigned layout, bool embedded_rf = false, bool indexed_rf = false)
        : rf(embedded_rf ? std::make_unique<sr::media::RfBundle>(sr::media::read_rf_bundle(file)) : nullptr),
          indexed(indexed_rf ? std::make_unique<sr::media::RfIndexed>(sr::media::read_rf_indexed(file)) : nullptr),
          timestamps(indexed ? indexed->video_index : rf ? rf->video_index : sr_video::legacy_index(file)),
          video_worker(file, timestamps, (rf || indexed) ? sr::media::RfBundle::width : 760,
                       (rf || indexed) ? sr::media::RfBundle::height : 488),
          sound(file), output(std::move(device)), channels(output ? output->channels() : layout) {
        if (channels != 2 && channels != 4) throw std::runtime_error("Unsupported media audio layout");
    }
};
Media::Media(const std::filesystem::path& file,bool output,unsigned channels)
    : Media(file,output ? sr::host::make_audio_output() : nullptr, channels) {}
Media::Media(const std::filesystem::path& file,std::unique_ptr<sr::host::AudioOutput> output,unsigned channels)
    : p(std::make_unique<Impl>(file,std::move(output),channels)) {}
Media::Media(const std::filesystem::path& file, EmbeddedRf)
    : p(std::make_unique<Impl>(file, nullptr, 2, true)) {}
Media::Media(const std::filesystem::path& file, IndexedRf, unsigned channels)
    : p(std::make_unique<Impl>(file, nullptr, channels, false, true)) {}
const sr::media::RfIndexed* Media::rf_indexed() const noexcept { return p->indexed.get(); }
const sr::media::RfField& Media::rf_field(unsigned hunk) const {
    const auto* i=rf_indexed();
    if (!i || hunk<unsigned(2*i->first_picture)) throw std::out_of_range("RF source hunk before clip");
    return i->fields.at(hunk-unsigned(2*i->first_picture));
}
Media::~Media() = default;
const sr::media::RfBundle* Media::rf_bundle() const noexcept { return p->rf.get(); }
unsigned Media::audio_channels() const { return p->channels; }
// The machine asks by source ordinal. The prefetch worker can cache an
// exact request but it never gets to choose which picture the player sees.
const std::vector<std::uint32_t>& Media::frame(int ordinal) { return p->video_worker.frame(ordinal); }
std::shared_ptr<const std::vector<std::uint32_t>> Media::frame_shared(int ordinal) {
    return p->video_worker.frame_shared(ordinal);
}
void Media::prefetch_frame(int ordinal) { p->video_worker.hint(ordinal); }
void Media::silence() { if(p->output) p->output->silence(); }
void Media::drain() { if(p->output) p->output->drain(); }
void Media::submit(const std::vector<short>& pcm) {if(p->output)p->output->submit(pcm);}
#if SR_DIAGNOSTICS
Media::VideoStats Media::video_stats() const { return p->video_worker.stats(); }
Media::OutputStats Media::output_stats() const {
    auto result=p->output ? p->output->stats() : OutputStats{};
    result.clipped_samples=p->clipped_samples; result.rendered_samples=p->rendered_samples;
    return result;
}
std::wstring Media::output_device() const { return p->output ? p->output->device_name() : L"No output device"; }
#endif
std::vector<short> Media::audio(int ordinal, int step, bool submit,
                                const std::vector<sr::EffectsSample> &effects,
                                const sr::DiscAudioField &field) {
    // Deterministic varispeed policy: one tick's forward disc interval, muted
    // for holds/reverse. This is an explicit approximation pending PR8210 tests.
    struct { std::array<short,max_picture_audio_samples*disc_pcm_channels> samples{}; } b;
    const unsigned nominal_count = p->audio_cadence.next(field.enabled);
    const unsigned count = field.sample_count ? field.sample_count : nominal_count;
    if (count > max_picture_audio_samples) throw std::runtime_error("Invalid field audio sample count");
    SR_DIAGNOSTIC(p->rendered_samples += count;)
    if (!effects.empty() && effects.size() != count)
        throw std::runtime_error("Sound-board/disc audio block length mismatch");
    std::fill(b.samples.begin(), b.samples.end(), 0);
    const bool valid = ordinal >= 0 && ordinal < int(p->timestamps.size());
    const auto timestamp = valid ? p->timestamps[ordinal] : 0;
    auto transport = field;
    transport.transport_enabled &= valid;
    sr::DiscAudioInterval interval;
    if (field.enabled)
        interval = p->sample_clock.begin_field(ordinal, step, timestamp, count, transport);
    else
        interval = {p->sample_clock.begin(ordinal, step, timestamp, count), step};
    const double start = interval.start;
    const int rate = interval.rate;
    if (rate > 0 && valid) {
        const double length = double(rate) * count;
        const std::int64_t first = static_cast<std::int64_t>(start),
                 last = static_cast<std::int64_t>(std::ceil(start + length)) + 1;
        if (p->pcm.empty() || first < p->pcm_base || first > p->pcm_base + std::int64_t(p->pcm.size() / 2)) {
            p->sound.seek(std::max<std::int64_t>(0,first-pcm_cache_history_samples));
            p->pcm.clear();
            p->pcm_base = 0;
        }
        while (p->pcm.empty() || p->pcm_base + std::int64_t(p->pcm.size() / 2) <= last) {
            std::vector<short> decoded;
            std::int64_t offset;
            if (!p->sound.next(decoded,offset)) break;
            if (p->pcm.empty())
                p->pcm_base = offset;
            if (offset >= p->pcm_base) {
                const size_t at = size_t(offset - p->pcm_base) * 2;
                p->pcm.resize(std::max(p->pcm.size(), at + decoded.size()));
                std::copy(decoded.begin(), decoded.end(), p->pcm.begin() + at);
            }
        }
        for (int n = 0; n < int(count); ++n) {
            const double at = start + double(rate) * n;
            // AAC decoders may return all 1024 samples of the last coded frame.
            // RF playback stops at the actual MP4 presentation end.
            if (p->indexed && at >= double(p->indexed->audio_samples)) break;
            const std::int64_t absolute = static_cast<std::int64_t>(at);
            double frac = at - absolute;
            if (p->indexed && absolute + 1 >= p->indexed->audio_samples) frac = 0;
            const std::int64_t relative = absolute - p->pcm_base;
            const size_t base = size_t(std::max<std::int64_t>(0, relative));
            const auto next = base + ((p->indexed && frac == 0.) ? 0 : 1);
            if (relative >= 0 && next * 2 + 1 < p->pcm.size())
                for (int c = 0; c < 2; ++c)
                    b.samples[n * 2 + c] =
                        short(p->pcm[base * 2 + c] * (1 - frac) + p->pcm[next * 2 + c] * frac);
        }
        // Bound the decoded cache while retaining interpolation history.
        if (p->pcm.size() > sr::disc_audio_sample_rate_hz * disc_pcm_channels) {
            const auto remove = std::max<std::int64_t>(0, first - p->pcm_base - pcm_cache_history_samples);
            p->pcm.erase(p->pcm.begin(), p->pcm.begin() + size_t(remove) * 2);
            p->pcm_base += remove;
        }
    }
    sr::SoundMix mix;
    const auto quantize=[&](float value) {
        const float sample=value*32768.f;
        SR_DIAGNOSTIC(if(sample < -32768.f || sample > 32767.f)++p->clipped_samples;)
        return short(std::clamp(sample,-32768.f,32767.f));
    };
    // DAC gains were applied before integration on the sound board. Add
    // the LaserDisc on the same left/right sides, without crossfeed.
    std::vector<short> result(count * p->channels);
    for (unsigned n = 0; n < count; ++n) {
        const auto effect = effects.empty() ? sr::EffectsSample{} : effects[n];
        const float disc_left=b.samples[n*2]/32768.f, disc_right=b.samples[n*2+1]/32768.f;
        if(p->channels==4) {
            const auto q=mix.quad(disc_left,disc_right,effect);
            for(unsigned c=0;c<4;++c)result[n*4+c]=quantize(q[c]);
        } else {
            const auto q=mix.stereo(disc_left,disc_right,effect);
            for(unsigned c=0;c<2;++c)result[n*2+c]=quantize(q[c]);
        }
    }
    if (submit && p->output) p->output->submit(result);
    return result;
}
