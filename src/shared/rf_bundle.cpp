#include "rf_bundle.hpp"

#include <charconv>
#include <limits>
#include <stdexcept>
#include <string_view>
extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
}

namespace sr::media {
namespace {
constexpr int ticks_per_second = 60000;
constexpr int ticks_per_field = 1001;
constexpr std::size_t max_disc_pictures = 100000;
constexpr unsigned mett = MKTAG('m','e','t','t');

[[noreturn]] void bad(const char* why) {
    throw std::runtime_error(std::string("RF bundle: ") + why);
}

struct Demux {
    AVFormatContext* format = nullptr;
    AVPacket* packet = av_packet_alloc();
    ~Demux() { av_packet_free(&packet); avformat_close_input(&format); }
};

void prefix(std::string_view& s, std::string_view value) {
    if (!s.starts_with(value)) bad("invalid Manchester record syntax/version");
    s.remove_prefix(value.size());
}

int number(std::string_view& s) {
    if (s.empty() || s.front() < '0' || s.front() > '9')
        bad("invalid Manchester record number");
    int value = 0;
    const auto [end, status] = std::from_chars(s.data(), s.data() + s.size(), value);
    if (status != std::errc{} || end == s.data())
        bad("Manchester record integer out of range");
    s.remove_prefix(end - s.data());
    return value;
}

unsigned hex(char c) {
    if (c >= '0' && c <= '9') return c-'0';
    if (c >= 'a' && c <= 'f') return c-'a'+10;
    bad("non-hex byte in Manchester record");
}

ManchesterField parse(std::string_view s, int& picture, int& parity) {
    // v1 is deliberately a closed grammar emitted by the prototype packer.
    // Do not validate packet checksums here. The game must see the same
    // bytes even for incomplete or checksum-bad receiver output.
    const bool scheduled = s.starts_with("{\"v\":2,");
    if (scheduled) {
        prefix(s, "{\"v\":2,\"field\":");
        const int field = number(s);
        picture = field / 2;
        prefix(s, ",\"parity\":");
        parity = number(s);
        if (parity != field % 2) bad("Manchester field parity mismatch");
    } else {
        prefix(s, "{\"v\":1,\"picture\":");
        picture = number(s);
        prefix(s, ",\"parity\":");
        parity = number(s);
    }
    prefix(s, ",\"bytes\":\"");
    const auto end = s.find('"');
    if (end == std::string_view::npos) bad("unterminated Manchester record");
    const auto bytes = s.substr(0,end);
    s.remove_prefix(end+1);
    ManchesterField result;
    if (bytes.size()%2 || bytes.size()/2>result.bytes.size()) bad("invalid Manchester record length");
    result.length = static_cast<std::uint8_t>(bytes.size()/2);
    for (unsigned i=0; i<result.length; ++i)
        result.bytes[i] = static_cast<std::uint8_t>(hex(bytes[2*i])*16+hex(bytes[2*i+1]));
    if (scheduled) {
        prefix(s, ",\"writes\":[");
        constexpr int field_period = 166833334; // 100 ps ticks per field, rounded up.
        for (unsigned i=0; i<result.length; ++i) {
            if (i) prefix(s,",");
            prefix(s,"[");
            const int tick=number(s);
            prefix(s,",");
            const int relative=number(s);
            prefix(s,"]");
            if (tick>=field_period || (i && unsigned(tick)<result.write_ticks.back()) || relative!=int(i))
                bad("invalid Manchester write order or deadline");
            result.write_ticks.push_back(static_cast<std::uint32_t>(tick));
        }
        prefix(s,"]");
    }
    if (s!="}") bad("unexpected Manchester record suffix");
    return result;
}

void stream_once(int& index, unsigned candidate) {
    if (index != -1) bad("ambiguous track");
    index = static_cast<int>(candidate);
}
}

RfBundle read_rf_bundle(const std::filesystem::path& file) {
    Demux d;
    if (!d.packet) throw std::bad_alloc();
    const auto path = file.u8string();
    if (avformat_open_input(&d.format, reinterpret_cast<const char*>(path.c_str()), nullptr, nullptr) < 0)
        bad("cannot open MP4");
    // MP4 headers already describe the stream types and time bases; no decoder
    // or sample conversion is needed to build this small startup index.
    int video=-1, audio=-1, metadata=-1;
    for (unsigned i=0; i<d.format->nb_streams; ++i) {
        const auto& params = *d.format->streams[i]->codecpar;
        if (params.codec_type==AVMEDIA_TYPE_VIDEO) stream_once(video,i);
        if (params.codec_type==AVMEDIA_TYPE_AUDIO) stream_once(audio,i);
        if (params.codec_type==AVMEDIA_TYPE_DATA && params.codec_tag==mett) stream_once(metadata,i);
    }
    if (metadata < 0) bad("missing embedded Manchester track");
    if (video < 0 || audio < 0) bad("missing video or audio track");
    auto& vs = *d.format->streams[video];
    const auto& ms = *d.format->streams[metadata];
    const auto& as = *d.format->streams[audio];
    if (vs.codecpar->codec_id!=AV_CODEC_ID_H264 ||
        vs.codecpar->width!=RfBundle::width || vs.codecpar->height!=RfBundle::height ||
        as.codecpar->codec_id!=AV_CODEC_ID_AAC || as.codecpar->sample_rate!=48000 ||
        as.codecpar->ch_layout.nb_channels!=2)
        bad("unsupported RF media profile");
    if (av_cmp_q(vs.time_base,{1,ticks_per_second}) || av_cmp_q(ms.time_base,{1,ticks_per_second}))
        bad("unexpected video or Manchester time base");
    if (vs.nb_frames<=0 || vs.nb_frames>static_cast<std::int64_t>(max_disc_pictures) ||
        ms.nb_frames!=2*vs.nb_frames)
        bad("video/Manchester count mismatch");
    RfBundle result;
    result.video_index.reserve(static_cast<std::size_t>(vs.nb_frames));
    result.fields.reserve(static_cast<std::size_t>(ms.nb_frames));
    // The RF packer provides an ordered no-B-frame video track. The MOV
    // demuxer already built its sample index from the container; use it
    // here rather than walking the video file a second time at startup.
    if (vs.start_time != 0 || vs.duration != vs.nb_frames*2*ticks_per_field ||
        avformat_index_get_entries_count(&vs) != vs.nb_frames || as.duration <= 0)
        bad("invalid video or audio sample table");
    for (int i=0; i<vs.nb_frames; ++i) {
        const auto* entry=avformat_index_get_entry(&vs,i);
        const auto pts=std::int64_t(i)*2*ticks_per_field;
        if (!entry || entry->timestamp != pts || entry->size <= 0)
            bad("unexpected video sample index");
        result.video_index.push_back(av_rescale_q(pts,vs.time_base,{1,10000000}));
    }
    // Request only the metadata packets in this demux instance. Playback
    // opens independent A/V decoders; media verification checks the full A/V
    // timeline and payload offline, not during this startup path.
    for (unsigned i=0; i<d.format->nb_streams; ++i)
        if (static_cast<int>(i)!=metadata) d.format->streams[i]->discard=AVDISCARD_ALL;
    int rc;
    while ((rc=av_read_frame(d.format,d.packet))>=0) {
        const auto& pkt=*d.packet;
        if (pkt.stream_index==metadata) {
            const auto pos=static_cast<std::int64_t>(result.fields.size());
            if (pos>=ms.nb_frames || pkt.pts!=pos*ticks_per_field ||
                pkt.dts!=pkt.pts || pkt.duration!=ticks_per_field)
                bad("unexpected or missing Manchester timestamp");
            if (!pkt.data || pkt.size<=0 || pkt.size>3000)
                bad("invalid Manchester sample size");
            int picture, parity;
            auto field=parse({reinterpret_cast<const char*>(pkt.data),static_cast<std::size_t>(pkt.size)},picture,parity);
            if (!pos) result.first_picture=picture;
            if (picture!=result.first_picture+pos/2 || parity!=pos%2)
                bad("Manchester ordinal/parity mismatch");
            result.fields.push_back(field);
        } else {
            bad("demux returned a discarded stream");
        }
        av_packet_unref(d.packet);
    }
    if (rc!=AVERROR_EOF || result.fields.size()!=2*result.video_index.size())
        bad("truncated or unreadable Manchester track");
    if (d.format->pb) result.startup_bytes_read=d.format->pb->bytes_read;
    return result;
}
}
