#include "audio_output.hpp"
#include <array>
#include <iostream>
#include <stdexcept>
int main() {
    try {
        auto audio=sr::host::make_audio_output();
        if(audio->channels()!=4) throw std::runtime_error("Windows audio must accept quad PCM");
        std::array<short,801*4> silence{};
        audio->submit({});
        bool rejected=false;
        try {audio->submit(std::span<const short>(silence.data(),3));}
        catch(const std::runtime_error&) {rejected=true;}
        if(!rejected) throw std::runtime_error("Partial quad frame accepted");
        rejected=false;
        std::array<short,1603*4> oversized{};
        try {audio->submit(oversized);} catch(const std::runtime_error&) {rejected=true;}
        if(!rejected) throw std::runtime_error("Oversized quad block accepted");
        for(unsigned n=0;n<12;++n) audio->submit(silence);
        audio->drain();
#if SR_DIAGNOSTICS
        auto stats=audio->stats();
        if(stats.submitted_samples!=12*801 || stats.queued_samples || stats.played_samples!=12*801 ||
            stats.resets || stats.completion_wait_timeouts)
            throw std::runtime_error("WASAPI drain/accounting failed");
        std::wcout << audio->device_name() << '\n';
#endif
        audio->submit(silence);
        audio->silence();
        audio->drain();
        audio->submit(silence);
        audio->drain();
#if SR_DIAGNOSTICS
        stats=audio->stats();
        if(stats.submitted_samples!=801 || stats.queued_samples || stats.resets!=1)
            throw std::runtime_error("WASAPI reset/restart accounting failed");
#endif
        std::cout << "Silent Windows quad stream, back pressure, drain and restart passed\n";
        return 0;
    } catch(const std::exception& error) {
        std::cerr << error.what() << '\n';return 1;
    }
}
