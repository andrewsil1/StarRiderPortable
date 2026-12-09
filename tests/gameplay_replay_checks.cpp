#include "core.hpp"
#include "sound_board.hpp"
#include "rf_presentation.hpp"
#include "initialized_nvram.hpp"
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>

namespace {
auto bytes(const std::filesystem::path& file) {
    std::ifstream stream(file, std::ios::binary);
    if (!stream) throw std::runtime_error("Cannot read replay state");
    return std::vector<unsigned char>{std::istreambuf_iterator<char>(stream), {}};
}
sr::Input decode(unsigned mask) {
    return {bool(mask&1), bool(mask&2), bool(mask&4), bool(mask&8), bool(mask&16),
            bool(mask&64), bool(mask&128), bool(mask&256), bool(mask&512),
            bool(mask&1024), bool(mask&2048)};
}
struct Frame {
    sr::VideoRequest request;
    std::vector<sr::EffectsSample> audio;
    std::vector<unsigned char> board, nvram;
};
void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
bool equal(const sr::VideoRequest& a, const sr::VideoRequest& b) {
    return a.frame==b.frame && a.step==b.step && a.displacement==b.displacement &&
           a.expanded==b.expanded && a.redraw==b.redraw && a.seek==b.seek &&
           a.transport_enabled==b.transport_enabled;
}
}

// Read externally supplied assets and ordinary input recording bytes. No game
// instructions, extracted constants or expected race outcome are embedded.
int main(int argc, char** argv) {
    try {
        if (argc!=3) throw std::runtime_error("Assets and ordinary-input recording required");
        const auto inputs=bytes(argv[2]);
        constexpr unsigned first=9000, count=32;
        check(inputs.size()%2==0 && inputs.size()/2>=first+count, "Recording too short");
        const sr::test::PrivateNvram settings(argv[1]);
        const auto seed_file=settings.directory/"seed.bin";
        const auto end_file=settings.directory/"end.bin";
        sr::load(argv[1], settings.file);
        sr::use_disc_sync_timing();
        Media media(std::filesystem::path(argv[1])/"video/StarRider_Indexed.mp4",Media::IndexedRf{});
        sr::load_indexed_rf(media);
        sr::SoundBoard sound(argv[1]);
        sr::connect_sound(&sound);
        struct Detach {
            ~Detach() {
                SR_DIAGNOSTIC(sr::observe_timing({});)
                sr::connect_sound(nullptr);
            }
        } detach;
        auto input=[&](unsigned field) {
            return decode(inputs[2*field] | unsigned(inputs[2*field+1])<<8);
        };
        for (unsigned field=0; field<first; ++field) {
            sr::tick(input(field));
            sr::take_sound_audio();
        }
        const auto seed=sr::startup_checkpoint();
        sr::save(seed_file); // Board checkpoints deliberately exclude persistent state.
        const auto initial_nvram=bytes(seed_file);
        auto replay=[&] {
            std::vector<Frame> frames;
            for (unsigned field=first; field<first+count; ++field) {
                const auto request=sr::tick(input(field));
                auto audio=sr::take_sound_audio();
                auto state=sr::startup_checkpoint();
                sr::save(end_file);
                frames.push_back({request, std::move(audio), std::move(state), bytes(end_file)});
            }
            return frames;
        };
        const auto reference=replay(); // Continue directly from the cold replay.
        auto restore=[&] {
            sr::load(argv[1], seed_file);
            sr::use_disc_sync_timing();
            sr::load_indexed_rf(media);
            sr::connect_sound(&sound);
            sr::restore_startup_checkpoint(seed);
            check(sr::startup_checkpoint()==seed, "Board restore differs");
            sr::save(end_file);
            check(bytes(end_file)==initial_nvram, "Persistent state restore differs");
        };
        auto compare=[&](const auto& candidate) {
            check(candidate.size()==reference.size(), "Replay length differs");
            for (unsigned i=0; i<count; ++i) {
                check(equal(reference[i].request, candidate[i].request), "Video request differs");
                check(reference[i].audio==candidate[i].audio, "PCM differs");
                check(reference[i].board==candidate[i].board, "Complete board state differs");
                check(reference[i].nvram==candidate[i].nvram, "Persistent state differs");
            }
        };
        restore();
        compare(replay());
#if SR_DIAGNOSTICS
        restore();
        unsigned observations=0;
        sr::observe_timing([&](const char*, int, int, int, int) { ++observations; });
        compare(replay());
        sr::observe_timing({});
        check(observations>0, "Passive observer was not exercised");
#endif
        std::cout << "PASS cold continuation and restored replay";
        SR_DIAGNOSTIC(std::cout << ", passive observation";)
        std::cout << '\n';
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
