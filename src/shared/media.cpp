#include "media.hpp"
#include "video_prefetch.hpp"
#include "decoder_ffmpeg.hpp"
#include "sound_mix.hpp"
#include "timing.hpp"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <stdexcept>
struct Media::Impl {
    sr_video::Prefetch video_worker;
    sr::media::AudioDecoder sound;
    std::unique_ptr<sr::host::AudioOutput> output;
    unsigned channels;
    std::vector<std::int64_t> timestamps;
    std::vector<short> pcm;
    std::int64_t pcm_base = 0;
    sr::DiscAudioCadence audio_cadence;
    sr::DiscSampleClock sample_clock;
    SR_DIAGNOSTIC(std::uint64_t clipped_samples=0, rendered_samples=0;)
    Impl(const std::filesystem::path& file,std::unique_ptr<sr::host::AudioOutput> device, unsigned layout)
        : video_worker(file), sound(file), output(std::move(device)), channels(output ? output->channels() : layout) {
        if (channels != 2 && channels != 4) throw std::runtime_error("Unsupported media audio layout");
        std::ifstream index(std::filesystem::path(file).concat(".frames"));
        std::int64_t stamp;
        while (index >> stamp) timestamps.push_back(stamp);
        if (timestamps.empty()) throw std::runtime_error("Missing .frames index");
    }
};
Media::Media(const std::filesystem::path& file,bool output,unsigned channels)
    : Media(file,output ? sr::host::make_audio_output() : nullptr, channels) {}
Media::Media(const std::filesystem::path& file,std::unique_ptr<sr::host::AudioOutput> output,unsigned channels)
    : p(std::make_unique<Impl>(file,std::move(output),channels)) {}
Media::~Media() = default;
unsigned Media::audio_channels() const { return p->channels; }
const std::vector<std::uint32_t>& Media::frame(int ordinal) { return p->video_worker.frame(ordinal); }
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
                                const std::vector<std::array<float, 2>> &effects,
                                const sr::DiscAudioField &field) {
    // Deterministic varispeed policy: one tick's forward disc interval, muted
    // for holds/reverse. This is an explicit approximation pending PR8210 tests.
    struct { std::array<short,3204> samples{}; } b;
    const unsigned nominal_count = p->audio_cadence.next(field.enabled);
    const unsigned count = field.sample_count ? field.sample_count : nominal_count;
    if (count > 1602) throw std::runtime_error("Invalid field audio sample count");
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
        double length = double(rate) * count;
        std::int64_t first = static_cast<std::int64_t>(start),
                 last = static_cast<std::int64_t>(std::ceil(start + length)) + 1;
        if (p->pcm.empty() || first < p->pcm_base || first > p->pcm_base + std::int64_t(p->pcm.size() / 2)) {
            p->sound.seek(std::max<std::int64_t>(0,first-4096));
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
                size_t at = size_t(offset - p->pcm_base) * 2;
                p->pcm.resize(std::max(p->pcm.size(), at + decoded.size()));
                std::copy(decoded.begin(), decoded.end(), p->pcm.begin() + at);
            }
        }
        for (int n = 0; n < int(count); ++n) {
            double at = start + double(rate) * n;
            std::int64_t absolute = static_cast<std::int64_t>(at);
            double frac = at - absolute;
            std::int64_t relative = absolute - p->pcm_base;
            size_t base = size_t(std::max<std::int64_t>(0, relative));
            if (relative >= 0 && (base + 1) * 2 + 1 < p->pcm.size())
                for (int c = 0; c < 2; ++c)
                    b.samples[n * 2 + c] =
                        short(p->pcm[base * 2 + c] * (1 - frac) + p->pcm[(base + 1) * 2 + c] * frac);
        }
        // Bound the decoded cache while retaining interpolation history.
        if (p->pcm.size() > 48000 * 2) {
            auto remove = std::max<std::int64_t>(0, first - p->pcm_base - 4096);
            p->pcm.erase(p->pcm.begin(), p->pcm.begin() + size_t(remove) * 2);
            p->pcm_base += remove;
        }
    }
    sr::SoundMix mix;
    // The board has integrated each DAC through its four gain latches. Its two
    // buses are front/rear effects, shared by left/right, as in the schematic.
    mix.dac1_front = 1;
    mix.dac2_rear = 1;
    std::vector<short> result(count * p->channels);
    for (unsigned n = 0; n < count; ++n) {
        auto quad = mix.quad(b.samples[n * 2] / 32768.f, b.samples[n * 2 + 1] / 32768.f,
                            effects.empty() ? 0 : effects[n][0], effects.empty() ? 0 : effects[n][1]);
        auto stereo = mix.stereo(b.samples[n * 2] / 32768.f, b.samples[n * 2 + 1] / 32768.f,
                                 effects.empty() ? 0 : effects[n][0], effects.empty() ? 0 : effects[n][1]);
        for (unsigned c = 0; c < p->channels; ++c) {
            const float sample = (p->channels == 4 ? quad[c] : stereo[c]) * 32768.f;
            SR_DIAGNOSTIC(if (sample < -32768.f || sample > 32767.f)
                ++p->clipped_samples;)
            result[n * p->channels + c] = short(std::clamp(sample, -32768.f, 32767.f));
        }
    }
    if (submit && p->output) p->output->submit(result);
    return result;
}
