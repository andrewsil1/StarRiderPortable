#include "core.hpp"
#include "sound_board.hpp"
#include "initialized_nvram.hpp"
#include <bit>
#include <fstream>
#include <iterator>
#include <iostream>
#include <stdexcept>
#include <string_view>

// Exercise the production core with diagnostics both present and absent. Emit
// deterministic checkpoints for cross-configuration comparison; never save NVRAM.
int main(int argc, char **argv) {
    try {
        if (argc != 3 && argc != 4) throw std::runtime_error("Assets and recorded ordinary inputs required");
        const bool baseline=argc==4 && std::string_view(argv[3])=="baseline";
        if(argc==4 && !baseline)throw std::runtime_error("Unknown comparison arm");
        std::ifstream fixture(argv[2],std::ios::binary);
        const std::vector<unsigned char> inputs{std::istreambuf_iterator<char>(fixture),{}};
        if(inputs.size()!=18000*2)throw std::runtime_error("Occlusion input fixture length mismatch");
        const sr::test::PrivateNvram settings(argv[1]);
        sr::load(argv[1],settings.file);
        sr::use_disc_sync_timing();
        if(!baseline)sr::load_disc_data(std::filesystem::path(argv[1])/"video/StarRider_H264.mp4");
        sr::SoundBoard sound(argv[1]);
        sr::connect_sound(&sound);
        std::uint64_t samples = 0, audio_hash = 14695981039346656037ull;
        auto hash = [](std::uint64_t &value, std::uint32_t word) {
            for (unsigned shift = 0; shift < 32; shift += 8) {
                value ^= (word >> shift) & 255;
                value *= 1099511628211ull;
            }
        };
        std::vector<std::uint32_t> pixels, black(640 * 480, 0xff000000u);
        bool gameplay=false,occlusion=false;
        for (unsigned field = 0; field < 18000; ++field) {
            const unsigned mask=inputs[field*2]|(unsigned(inputs[field*2+1])<<8);
            // Recorded keyboard inputs from the baseline road-center driver.
            // No RAM, ROM, scores, geometry or settings are patched by this test.
            const sr::Input input{bool(mask&1),bool(mask&2),bool(mask&4),bool(mask&8),bool(mask&16),
                bool(mask&64),bool(mask&128),bool(mask&256),bool(mask&512),bool(mask&1024),bool(mask&2048)};
            const auto request = sr::tick(input);
            if (!request.redraw) throw std::runtime_error("Physical field failed to return");
            gameplay|=sr::read_memory(0xa10e)==2;
            occlusion|=sr::read_memory(0xa13c)>0 && sr::read_memory(0xa140)>0 &&
                (sr::read_memory(0xa13d)*256+sr::read_memory(0xa13e))>0;
            const auto audio = sr::take_sound_audio();
            samples += audio.size();
            for (auto sample : audio) for (float channel : sample)
                hash(audio_hash, std::bit_cast<std::uint32_t>(channel));
            const auto ticks = std::uint64_t(field + 1) * 400400;
            if (sound.cycles() != ticks / 12 || samples != (ticks / 12) * 48000 / 2000000)
                throw std::runtime_error("Physical sound/audio cadence changed");
            if ((field + 1) % 500 == 0) {
                std::uint64_t ram_hash = 14695981039346656037ull, image_hash = ram_hash;
                // These are RAM addresses, never PIA or other I/O registers.
                for (int address = 0xa000; address < 0xc000; ++address)
                    hash(ram_hash, sr::read_memory(address));
                sr::composite(pixels, black);
                for (auto pixel : pixels) hash(image_hash, pixel);
                std::cout << field + 1 << ',' << request.frame << ',' << request.step << ','
                          << request.displacement << ',' << request.expanded << ','
                          << sr::program_counter() << ',' << ram_hash << ',' << image_hash << ','
                          << audio_hash << ',' << samples << '\n';
            }
        }
        if(!gameplay || (!baseline && !occlusion) || sr::read_memory(0xa10e)!=10)
            throw std::runtime_error("Recorded gameplay did not exercise accepted mask geometry and finish");
        sr::connect_sound(nullptr);
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
