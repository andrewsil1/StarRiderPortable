#include "audio_completion_wait.hpp"
#include <iostream>
#include <stdexcept>
void require(bool b) { if (!b) throw std::runtime_error("completion wait check failed"); }
int main() {
    int resets=0, waits=0;
    auto reset=[&] { ++resets; };
    require(sr::wait_for_audio_completion([] { return false; }, reset, [&] { ++waits; return true; }));
    require(resets==0 && waits==0);
    // Completion between the first ownership check and event reset cannot be lost.
    bool pending=true;
    require(sr::wait_for_audio_completion([&] { return pending; }, [&] { pending=false; }, [&] { ++waits; return false; }));
    require(waits==0);
    // Notification for another slot must not authorize overwriting this one.
    pending=true; resets=0;
    require(sr::wait_for_audio_completion([&] { return pending; }, reset, [&] { if (++waits==3) pending=false; return true; }));
    require(waits==3 && resets==3 && !pending);
    // A bounded timeout returns failure with slot ownership unchanged.
    pending=true; resets=0; waits=0;
    require(!sr::wait_for_audio_completion([&] { return pending; }, reset, [&] { ++waits; return false; }));
    require(pending && waits==1 && resets==1);
    // Event API failures propagate rather than allowing reuse.
    bool threw=false;
    try { sr::wait_for_audio_completion([] { return true; }, [] { throw std::runtime_error("event error"); }, [] { return true; }); }
    catch (const std::runtime_error &) { threw=true; }
    require(threw);
    std::cout << "5 completion-wait checks passed\n";
}
