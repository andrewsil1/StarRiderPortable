#include "audio_output.hpp"
#include "audio_completion_wait.hpp"
#include <algorithm>
#include <chrono>
#include <cstring>
#include <sstream>
#include <stdexcept>
#include <windows.h>
#include <audioclient.h>
#include <mmdeviceapi.h>
#include <functiondiscoverykeys_devpkey.h>
#include <ksmedia.h>
#include <wrl/client.h>
namespace sr::host {
namespace {
void checked(HRESULT result, const char* operation) {
    if (FAILED(result)) {
        std::ostringstream message;
        message << operation << " failed (HRESULT 0x" << std::hex << unsigned(result) << ')';
        throw std::runtime_error(message.str());
    }
}
struct ComApartment {
    HRESULT result = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    ComApartment() {
        if (result != RPC_E_CHANGED_MODE) checked(result, "Audio COM initialization");
    }
    ~ComApartment() { if (SUCCEEDED(result)) CoUninitialize(); }
};
struct Event {
    HANDLE handle = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    Event() { if (!handle) throw std::runtime_error("Cannot create audio completion event"); }
    ~Event() { CloseHandle(handle); }
};
}
// The native Windows endpoint receives FL/FR/BL/BR in speaker-mask order.
// Use the device padding to decide how much room is left; a submitted sample
// is not necessarily one the endpoint has already played.
class Win32Audio final : public AudioOutput {
    // Declaration order keeps COM and the event alive until every client releases.
    ComApartment apartment;
    Event completion;
    Microsoft::WRL::ComPtr<IMMDevice> endpoint;
    Microsoft::WRL::ComPtr<IAudioClient> client;
    Microsoft::WRL::ComPtr<IAudioRenderClient> render;
    UINT32 capacity = 0;
    bool started = false;
#if SR_DIAGNOSTICS
    std::uint64_t submitted_samples = 0, busy_slot_waits = 0, completion_wait_timeouts = 0;
    std::uint64_t observed_empty_queue_events = 0;
    unsigned resets = 0;
    double busy_slot_wait_ms = 0;
#endif
    UINT32 padding() const {
        UINT32 frames = 0;
        checked(client->GetCurrentPadding(&frames), "Audio padding query");
        return frames;
    }
    template<class Pending> void wait_until(Pending pending, bool count_busy) {
        if (!pending()) return;
        SR_DIAGNOSTIC(if (count_busy) ++busy_slot_waits;)
        const auto began = std::chrono::steady_clock::now();
        const auto limit = began + std::chrono::seconds(2);
        const bool completed = sr::wait_for_audio_completion(pending,
            [&] {
                if (!ResetEvent(completion.handle))
                    throw std::runtime_error("Audio completion event reset failed");
            }, [&] {
                const auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(
                    limit - std::chrono::steady_clock::now()).count();
                if (remaining <= 0) return false;
                const auto status = WaitForSingleObject(completion.handle, DWORD(remaining));
                if (status == WAIT_FAILED) throw std::runtime_error("Audio completion wait failed");
                return status == WAIT_OBJECT_0;
            });
        SR_DIAGNOSTIC(if (count_busy) busy_slot_wait_ms +=
            std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-began).count();)
        if (!completed) {
            SR_DIAGNOSTIC(++completion_wait_timeouts;)
            throw std::runtime_error("Audio completion timed out after two seconds");
        }
    }
  public:
    Win32Audio() {
        Microsoft::WRL::ComPtr<IMMDeviceEnumerator> devices;
        checked(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
            IID_PPV_ARGS(devices.GetAddressOf())), "Audio device enumeration");
        checked(devices->GetDefaultAudioEndpoint(eRender,eConsole,endpoint.GetAddressOf()), "Default audio endpoint");
        checked(endpoint->Activate(__uuidof(IAudioClient),CLSCTX_ALL,nullptr,
            reinterpret_cast<void**>(client.GetAddressOf())), "Audio client activation");
        WAVEFORMATEXTENSIBLE format{};
        format.Format = {WAVE_FORMAT_EXTENSIBLE,4,48000,384000,8,16,22};
        format.Samples.wValidBitsPerSample = 16;
        format.dwChannelMask = KSAUDIO_SPEAKER_QUAD; // Interleaved FL, FR, BL, BR.
        format.SubFormat = KSDATAFORMAT_SUBTYPE_PCM;
        // The shared Windows engine owns speaker mapping/downmix and resampling.
        // Retain roughly the previous four-field capacity, with no startup reserve.
        checked(client->Initialize(AUDCLNT_SHAREMODE_SHARED,
            AUDCLNT_STREAMFLAGS_EVENTCALLBACK | AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM |
            AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY, 667500, 0, &format.Format, nullptr), "Quad audio initialization");
        checked(client->SetEventHandle(completion.handle), "Audio event registration");
        checked(client->GetBufferSize(&capacity), "Audio buffer size query");
        if (!capacity) throw std::runtime_error("Empty audio endpoint buffer");
        checked(client->GetService(IID_PPV_ARGS(render.GetAddressOf())), "Audio render service");
    }
    ~Win32Audio() override { if (client && started) client->Stop(); }
    unsigned channels() const override { return 4; }
    void submit(std::span<const short> samples) override {
        if (samples.size()%4 || samples.size()>1602*4)
            throw std::runtime_error("Invalid quad device audio block");
        if (samples.empty()) return;
        SR_DIAGNOSTIC(if (started && submitted_samples && !padding()) ++observed_empty_queue_events;)
        // GetBuffer grants ownership only of available endpoint frames. Copy and
        // release each portion before starting/waiting; never overwrite queued PCM.
        while (!samples.empty()) {
            wait_until([&] { return padding() == capacity; }, true);
            const auto frames = std::min<UINT32>(UINT32(samples.size()/4),capacity-padding());
            if (!frames) continue;
            BYTE* destination = nullptr;
            checked(render->GetBuffer(frames,&destination), "Audio render buffer acquisition");
            std::memcpy(destination,samples.data(),frames*8);
            checked(render->ReleaseBuffer(frames,0), "Audio render buffer release");
            SR_DIAGNOSTIC(submitted_samples += frames;)
            samples = samples.subspan(frames*4);
            if (!started) {
                checked(client->Start(), "Audio start");
                started = true;
            }
        }
    }
    void silence() override {
        checked(client->Stop(), "Audio stop");
        started = false;
        checked(client->Reset(), "Audio reset");
        SR_DIAGNOSTIC(submitted_samples = 0; ++resets;)
    }
    void drain() override { if (started) wait_until([&] { return padding() != 0; }, false); }
#if SR_DIAGNOSTICS
    AudioOutputStats stats() const override {
        AudioOutputStats result;
        const auto queued = padding();
        result.position_valid = true;
        result.submitted_samples = submitted_samples;
        result.queued_samples = queued;
        result.played_samples = submitted_samples >= queued ? submitted_samples-queued : 0;
        // WASAPI has one endpoint ring buffer, unlike WaveOut's four headers.
        result.active_buffers = queued ? 1 : 0;
        result.resets = resets;
        result.busy_slot_waits = busy_slot_waits;
        result.busy_slot_wait_ms = busy_slot_wait_ms;
        result.completion_wait_timeouts = completion_wait_timeouts;
        result.observed_empty_queue_events = observed_empty_queue_events;
        return result;
    }
    std::wstring device_name() const override {
        Microsoft::WRL::ComPtr<IPropertyStore> properties;
        checked(endpoint->OpenPropertyStore(STGM_READ,properties.GetAddressOf()), "Audio endpoint properties");
        PROPVARIANT name{};
        const auto status = properties->GetValue(PKEY_Device_FriendlyName,&name);
        const std::wstring result = SUCCEEDED(status) && name.vt == VT_LPWSTR ? name.pwszVal : L"Default audio endpoint";
        PropVariantClear(&name);
        WAVEFORMATEX* mix = nullptr;
        checked(client->GetMixFormat(&mix), "Audio engine mix format query");
        const auto endpoint_channels = mix->nChannels;
        const auto endpoint_rate = mix->nSamplesPerSec;
        CoTaskMemFree(mix);
        return result + L" (WASAPI shared, 48 kHz 16-bit FL/FR/BL/BR; Windows speaker conversion; endpoint " +
            std::to_wstring(endpoint_channels) + L" channels at " + std::to_wstring(endpoint_rate) + L" Hz)";
    }
#endif
};
std::unique_ptr<AudioOutput> make_audio_output() { return std::make_unique<Win32Audio>(); }
} // namespace sr::host
