#pragma once
namespace sr {
// Reset before rechecking ownership: a completion racing with ResetEvent
// either makes pending() false or signals the event for the following wait.
// Completion notifications can concern a different slot or be spurious.
template<class Pending, class Reset, class Wait>
bool wait_for_audio_completion(Pending pending, Reset reset, Wait wait) {
    while (pending()) {
        reset();
        if (pending() && !wait())
            return false;
    }
    return true;
}
} // namespace sr
