#pragma once
#include "core.hpp"
#include "sound_board.hpp"
#include "field_pipeline.hpp"
#include <chrono>
#include <filesystem>

namespace sr::test {
// Integration replays need factory settings, never a user's scores/adjustments.
// Let the production ROM initialize blank CMOS and acknowledge its first-run
// prompt with the ordinary Advance switch. No CMOS values or checksums are patched.
inline void initialize_nvram(const std::filesystem::path& assets,
                             const std::filesystem::path& destination) {
    sr::load(assets, destination); // Caller supplies a new, nonexistent private file.
    sr::use_disc_sync_timing();
    sr::load_disc_data(assets / "video/StarRider_H264.mp4");
    sr::SoundBoard sound(assets);
    sr::connect_sound(&sound);
    struct Disconnect { ~Disconnect() { sr::connect_sound(nullptr); } } disconnect;
    for(unsigned field=0;field<6500;++field) {
        sr::Input input;
        input.advance=field>=6000 && field<6120;
        sr::prepare_field(input);
    }
    sr::save(destination);
}

struct PrivateNvram {
    std::filesystem::path directory, file;
    explicit PrivateNvram(const std::filesystem::path& assets) {
        directory=std::filesystem::current_path()/
            ("sr-test-nvram-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        std::filesystem::create_directory(directory);
        file=directory/"factory.bin";
        try { initialize_nvram(assets,file); }
        catch(...) { std::error_code error;std::filesystem::remove_all(directory,error);throw; }
    }
    ~PrivateNvram() { std::error_code error;std::filesystem::remove_all(directory,error); }
    PrivateNvram(const PrivateNvram&)=delete;
    PrivateNvram& operator=(const PrivateNvram&)=delete;
};
}
