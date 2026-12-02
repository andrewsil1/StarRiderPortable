#include "rf_indexed.hpp"
#include "rf_bundle.hpp"
#include "disc_audio.hpp"
#include <charconv>
#include <fstream>
#include <limits>
#include <stdexcept>
#include <string_view>
extern "C" {
#include <libavformat/avformat.h>
}
namespace sr::media {
namespace {
constexpr int field_delta = ntsc_rate_denominator;
constexpr int clock_hz = ntsc_field_rate_numerator;
// The format stores metadata as one binary data-track sample per field.
// The VBI information and game data come from the original Manchester
// data, extracted ahead of time and stored in the MP4.
constexpr unsigned mett = MKTAG('m', 'e', 't', 't');
[[noreturn]] void fail(const char* why) {
    throw std::runtime_error(std::string("RF index: ") + why);
}
struct Format {
    AVFormatContext* p = nullptr;
    ~Format() {
        avformat_close_input(&p);
    }
};
void take(std::string_view& s, std::string_view key) {
    if (!s.starts_with(key))
        fail("invalid field record");
    s.remove_prefix(key.size());
}
std::uint32_t num(std::string_view& s) {
    std::uint32_t v = 0;
    auto r = std::from_chars(s.data(), s.data() + s.size(), v);
    if (r.ec != std::errc{})
        fail("invalid integer");
    s.remove_prefix(r.ptr - s.data());
    return v;
}
unsigned hex(char c) {
    if (c >= '0' && c <= '9')
        return unsigned(c - '0');
    if (c >= 'a' && c <= 'f')
        return unsigned(c - 'a') + 10;
    fail("invalid hex");
}
std::string_view hexstr(std::string_view& s, unsigned n) {
    if (s.size() < n)
        fail("short digest");
    auto value = s.substr(0, n);
    for (auto c : value)
        (void)hex(c);
    s.remove_prefix(n);
    return value;
}
auto stores(std::string_view& s) {
    std::vector<RfStore> r;
    take(s, "[");
    while (!s.starts_with("]")) {
        if (r.size() == receiver_sram_bytes)
            fail("too many stores");
        if (!r.empty())
            take(s, ",");
        take(s, "[");
        auto t = num(s);
        take(s, ",");
        auto slot = num(s);
        take(s, ",");
        auto b = num(s);
        take(s, "]");
        if (t >= rf_store_tick_limit || slot >= receiver_sram_bytes || b > 255
            || (r.empty() ? slot != 0 : t <= r.back().tick))
            fail("invalid store order");
        r.push_back({t, std::uint8_t(slot), std::uint8_t(b)});
    }
    take(s, "]");
    return r;
}
RfField parse(std::string_view s, bool first) {
    RfField r{};
    take(s, "{\"v\":3,\"hunk\":");
    r.hunk = num(s);
    if (r.hunk >= canonical_rf_field_count)
        fail("invalid disc ordinal");
    take(s, ",\"picture\":");
    if (num(s) != r.hunk / fields_per_picture)
        fail("picture index mismatch");
    take(s, ",\"parity\":");
    if (num(s) != r.hunk % fields_per_picture)
        fail("field parity mismatch");
    take(s, ",\"avld\":\"");
    auto a = hexstr(s, 32);
    take(s, "\"");
    for (size_t i = 0; i < 16; ++i)
        r.avld[i] = std::uint8_t(16 * hex(a[2 * i]) + hex(a[2 * i + 1]));
    if (((std::uint32_t(r.avld[0]) << 16) | (std::uint32_t(r.avld[1]) << 8) | r.avld[2]) != r.hunk)
        fail("AVLD hunk mismatch");
    take(s, ",\"header\":");
    r.header = stores(s);
    take(s, ",\"body\":");
    r.body = stores(s);
    if (!r.header.empty() && !r.body.empty() && r.header.back().tick >= r.body.front().tick)
        fail("overlapping header and body");
    // Older files include an optional provenance block in the first record.
    // Check its format and clock units, not the source fingerprints.
    if (first && s.starts_with(",\"identity\":")) {
        take(s, ",\"identity\":{\"avi\":\"");
        hexstr(s, 64);
        take(s, "\",\"chd\":\"");
        hexstr(s, 40);
        take(s, "\",\"avld\":\"");
        hexstr(s, 64);
        take(s, "\",\"ticks_per_second\":10000000000,\"index_sha256\":\"");
        hexstr(s, 64);
        take(s, "\",\"av_sha256\":\"");
        hexstr(s, 64);
        take(s, "\"}");
    }
    take(s, "}");
    if (!s.empty())
        fail("unexpected field record suffix");
    return r;
}
void stream_once(AVStream*& s, AVStream* found) {
    if (s)
        fail("ambiguous tracks");
    s = found;
}
}
// Keep the two timelines tied together without deriving gameplay bytes
// from lossy H.264 pixels. We read the timed metadata samples directly.
// FFmpeg supplies the container offsets and decodes A/V separately.
RfIndexed read_rf_indexed(const std::filesystem::path& file) {
    Format fmt;
    const auto name = file.u8string();
    if (avformat_open_input(&fmt.p, reinterpret_cast<const char*>(name.c_str()), nullptr, nullptr)
        < 0)
        fail("cannot open media");
    AVStream *video = nullptr, *audio = nullptr, *metadata = nullptr;
    for (unsigned i = 0; i < fmt.p->nb_streams; ++i) {
        auto* const s = fmt.p->streams[i];
        const auto& p = *s->codecpar;
        if (p.codec_type == AVMEDIA_TYPE_VIDEO)
            stream_once(video, s);
        if (p.codec_type == AVMEDIA_TYPE_AUDIO)
            stream_once(audio, s);
        if (p.codec_type == AVMEDIA_TYPE_DATA && p.codec_tag == mett)
            stream_once(metadata, s);
    }
    if (!video || !audio || !metadata)
        fail("missing media track");
    const auto& v = *video->codecpar;
    const auto& a = *audio->codecpar;
    if (v.codec_id != AV_CODEC_ID_H264 || v.width != RfBundle::width || v.height != RfBundle::height
        || a.codec_id != AV_CODEC_ID_AAC || a.sample_rate != disc_audio_sample_rate_hz
        || a.ch_layout.nb_channels != 2)
        fail("wrong media profile");
    if (av_cmp_q(video->time_base, {1, clock_hz}) || av_cmp_q(metadata->time_base, {1, clock_hz}))
        fail("invalid timebase");
    const auto vn = avformat_index_get_entries_count(video),
               mn = avformat_index_get_entries_count(metadata);
    if (vn <= 0 || vn > canonical_rf_picture_count || video->nb_frames != vn
        || metadata->nb_frames != mn || mn != int(fields_per_picture) * vn)
        fail("missing sample table entries");
    const auto file_size = std::filesystem::file_size(file);
    RfIndexed result{};
    if (av_cmp_q(audio->time_base, {1, disc_audio_sample_rate_hz}) || audio->start_time != 0
        || audio->duration <= 0)
        fail("invalid audio presentation range");
    result.audio_samples = audio->duration;
    result.digest = 14695981039346656037ull;
    std::ifstream src(file, std::ios::binary);
    if (!src)
        fail("cannot position metadata reader");
    // MOV provides packet tables at open time. Read only the compact metadata
    // payload; don't demux or decode the entire picture/audio stream to start.
    for (int i = 0; i < vn; ++i) {
        const auto* e = avformat_index_get_entry(video, i);
        if (!e
            || e->timestamp != std::int64_t(i) * fields_per_picture * field_delta
            || e->pos < 0
            || e->size <= 0
            || std::uint64_t(e->pos) + std::uint64_t(e->size) > file_size)
            fail("invalid video sample table");
        result.video_index.push_back(
            av_rescale_q(e->timestamp, video->time_base, {1, media_timestamp_ticks_per_second}));
    }
    std::uint64_t previous_end = 0;
    for (int i = 0; i < mn; ++i) {
        const auto* e = avformat_index_get_entry(metadata, i);
        if (!e
            || e->timestamp != std::int64_t(i) * field_delta
            || e->pos < 0
            || e->size <= 0
            || unsigned(e->size) > max_rf_metadata_sample_bytes)
            fail("invalid metadata sample table");
        const auto pos = std::uint64_t(e->pos), end = pos + std::uint64_t(e->size);
        if (pos < previous_end || end > file_size)
            fail("metadata payload outside file");
        if (pos != previous_end)
            src.seekg(e->pos);
        std::string rec(std::size_t(e->size), '\0');
        if (!src.read(rec.data(), e->size))
            fail("incomplete metadata payload");
        previous_end = end;
        auto f = parse(rec, i == 0);
        if (i == 0) {
            if (f.hunk % fields_per_picture)
                fail("clip starts on B");
            result.first_picture = int(f.hunk / fields_per_picture);
        }
        if (f.hunk != std::uint32_t(fields_per_picture * result.first_picture + i))
            fail("missing or out-of-order field");
        for (unsigned char b : rec) {
            result.digest ^= b;
            result.digest *= 1099511628211ull;
        }
        result.metadata_bytes += rec.size();
        result.fields.emplace_back(std::move(f));
    }
    return result;
}
}
