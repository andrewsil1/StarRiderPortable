#include "audio_output.hpp"
#include "audio_completion_wait.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <stdexcept>
#include <windows.h>
#include <mmsystem.h>
namespace sr::host {
class Win32Audio final : public AudioOutput {
    HWAVEOUT wave = nullptr;
    HANDLE completion_event = nullptr;
    struct Buffer {
        WAVEHDR header{};
        std::array<short, 3204> samples{};
        bool prepared = false;
    };
    std::array<Buffer, 4> buffers;
    unsigned slot = 0;
#if SR_DIAGNOSTICS
    std::uint64_t submitted_samples = 0;
    unsigned resets = 0, busy_slot_resets = 0;
    std::uint64_t busy_slot_waits = 0, completion_wait_timeouts = 0;
    std::uint64_t observed_empty_queue_events = 0;
    double busy_slot_wait_ms = 0;

#endif
    void wait_buffer(Buffer &b, bool count_busy) {
        if (!b.prepared || (b.header.dwFlags & WHDR_DONE))
            return;
        SR_DIAGNOSTIC(if (count_busy)
            ++busy_slot_waits;)
        const auto began = std::chrono::steady_clock::now();
        const auto limit = began + std::chrono::seconds(2);
        const bool completed = sr::wait_for_audio_completion(
            [&] { return !(b.header.dwFlags & WHDR_DONE); },
            [&] {
                if (!ResetEvent(completion_event))
                    throw std::runtime_error("Audio completion event reset failed");
            },
            [&] {
                const auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(
                    limit - std::chrono::steady_clock::now()).count();
                if (remaining <= 0)
                    return false;
                const DWORD status = WaitForSingleObject(completion_event, DWORD(remaining));
                if (status == WAIT_FAILED)
                    throw std::runtime_error("Audio completion wait failed");
                return status == WAIT_OBJECT_0;
            });
        SR_DIAGNOSTIC(if (count_busy)
            busy_slot_wait_ms += std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - began).count();)
        if (!completed) {
            SR_DIAGNOSTIC(++completion_wait_timeouts;)
            // Propagate device failure rather than overwrite owned PCM or flush
            // healthy queued buffers as a timing-recovery shortcut.
            throw std::runtime_error("Audio completion timed out after two seconds");
        }
    }
  public:
    ~Win32Audio() override {
        if (wave) {
            waveOutReset(wave);
            for (auto &b : buffers)
                if (b.prepared)
                    waveOutUnprepareHeader(wave, &b.header, sizeof(WAVEHDR));
            waveOutClose(wave);
        }
        if (completion_event)
            CloseHandle(completion_event);
    }
    Win32Audio() {
        WAVEFORMATEX wf{WAVE_FORMAT_PCM, 2, 48000, 192000, 4, 16, 0};
        completion_event=CreateEventW(nullptr,TRUE,FALSE,nullptr);
        if (!completion_event) throw std::runtime_error("Cannot create audio completion event");
        if (waveOutOpen(&wave,WAVE_MAPPER,&wf,reinterpret_cast<DWORD_PTR>(completion_event),0,CALLBACK_EVENT) != MMSYSERR_NOERROR) {
            CloseHandle(completion_event); completion_event=nullptr;
            throw std::runtime_error("Cannot open audio output");
        }
    }
    Win32Audio(const Win32Audio&) = delete;
    Win32Audio& operator=(const Win32Audio&) = delete;
    void submit(std::span<const short> samples) override;
    void silence() override;
    void drain() override;
#if SR_DIAGNOSTICS
    AudioOutputStats stats() const override;
    std::wstring device_name() const override;
#endif
};
void Win32Audio::silence() {
    if (!wave)
        return;
    if (waveOutReset(wave) != MMSYSERR_NOERROR)
        throw std::runtime_error("Explicit audio reset failed");
    SR_DIAGNOSTIC(submitted_samples = 0;)
    SR_DIAGNOSTIC(++resets;)
}
void Win32Audio::drain() {
    // Explicit successful end-of-stream path. Destruction still cancels on exit.
    for (auto &buffer : buffers)
        wait_buffer(buffer, false);
}

#if SR_DIAGNOSTICS
AudioOutputStats Win32Audio::stats() const {
    AudioOutputStats result;
    result.submitted_samples = submitted_samples;
    result.resets = resets;
    result.busy_slot_resets = busy_slot_resets;
    result.busy_slot_waits = busy_slot_waits;
    result.completion_wait_timeouts = completion_wait_timeouts;
    result.observed_empty_queue_events = observed_empty_queue_events;
    result.busy_slot_wait_ms = busy_slot_wait_ms;
    for (const auto &buffer : buffers)
        result.active_buffers += buffer.prepared && !(buffer.header.dwFlags & WHDR_DONE);
    if (wave) {
        MMTIME position{};
        position.wType = TIME_SAMPLES;
        if (waveOutGetPosition(wave, &position, sizeof(position)) == MMSYSERR_NOERROR &&
            position.wType == TIME_SAMPLES && position.u.sample <= submitted_samples) {
            result.position_valid = true;
            result.played_samples = position.u.sample;
            result.queued_samples = submitted_samples - position.u.sample;
        }
    }
    return result;
}
#endif

#if SR_DIAGNOSTICS
std::wstring Win32Audio::device_name() const {
    UINT device;
    WAVEOUTCAPSW caps{};
    if (wave && waveOutGetID(wave, &device) == MMSYSERR_NOERROR &&
        waveOutGetDevCapsW(device, &caps, sizeof(caps)) == MMSYSERR_NOERROR)
        return caps.szPname;
    return L"No output device information";
}
#endif

void Win32Audio::submit(std::span<const short> samples) {
    if (samples.size()%2 || samples.size()>3204) throw std::runtime_error("Invalid device audio block");
    auto &b = buffers[slot++ % buffers.size()];
    wait_buffer(b, true);
    if (b.prepared) {
        if (waveOutUnprepareHeader(wave, &b.header, sizeof(WAVEHDR)) != MMSYSERR_NOERROR)
            throw std::runtime_error("Audio unprepare failed");
        b.prepared = false;
    }
    std::copy(samples.begin(),samples.end(),b.samples.begin());
#if SR_DIAGNOSTICS
    if (submitted_samples && std::none_of(buffers.begin(), buffers.end(),
            [](const auto &buffer) {
                return buffer.prepared && !(buffer.header.dwFlags & WHDR_DONE);
            }))
        ++observed_empty_queue_events;

#endif
    b.header = {};
    b.header.lpData = reinterpret_cast<LPSTR>(b.samples.data());
    b.header.dwBufferLength = DWORD(samples.size_bytes());
    if (waveOutPrepareHeader(wave, &b.header, sizeof(WAVEHDR)) != MMSYSERR_NOERROR)
        throw std::runtime_error("Audio prepare failed");
    b.prepared = true;
    if (waveOutWrite(wave, &b.header, sizeof(WAVEHDR)) != MMSYSERR_NOERROR)
        throw std::runtime_error("Audio write failed");
    SR_DIAGNOSTIC(submitted_samples += samples.size()/2;)
}
std::unique_ptr<AudioOutput> make_audio_output() { return std::make_unique<Win32Audio>(); }
} // namespace sr::host
