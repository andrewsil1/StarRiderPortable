#include "audio_output.hpp"
#include <stdexcept>
namespace sr::host {
// Decode-only Linux builds can inject an output adapter. Fail explicitly if a
// caller requests a default device before a Linux sound backend is installed.
std::unique_ptr<AudioOutput> make_audio_output() {
    throw std::runtime_error("No default audio output adapter; inject a host AudioOutput");
}
}
