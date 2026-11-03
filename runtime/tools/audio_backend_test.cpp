// Run the actual backend negotiation and callback against a fake device. No speakers/drivers.
#include <cassert>
#include <cstring>
#include <string>
#include <vector>
#include <cstdlib>
#include <cstdint>
static int capacity = 6, configured = 0;
static bool reject_layout = false, reject_start = false, opened_stereo = false;
static bool has_saved = true;
static std::string saved = "surround", written;
#include <SDL3/SDL.h>
static SDL_AudioStreamCallback callback = nullptr;
static std::vector<int16_t> received;
static bool fake_init(SDL_InitFlags) { return true; }
static bool fake_format(SDL_AudioDeviceID, SDL_AudioSpec *spec, int *) {
    *spec = {SDL_AUDIO_S16, opened_stereo && configured == 6 ? 2 : capacity, 48000};
    return true;
}
static SDL_AudioStream *fake_open(SDL_AudioDeviceID, const SDL_AudioSpec *spec, SDL_AudioStreamCallback cb, void *) {
    configured = spec->channels;
    callback = cb;
    return reinterpret_cast<SDL_AudioStream *>(1);
}
static bool fake_resume(SDL_AudioStream *) { return !(reject_start && configured == 6); }
static void fake_destroy(SDL_AudioStream *) {}
static bool fake_put(SDL_AudioStream *, const void *data, int len) {
    const auto *p = static_cast<const int16_t *>(data);
    received.insert(received.end(), p, p + len / 2);
    return true;
}
static SDL_AudioDeviceID fake_device(SDL_AudioStream *) { return 1; }
#define SDL_InitSubSystem fake_init
#define SDL_GetAudioDeviceFormat fake_format
#define SDL_OpenAudioDeviceStream fake_open
#define SDL_ResumeAudioStreamDevice fake_resume
#define SDL_DestroyAudioStream fake_destroy
#define SDL_PutAudioStreamData fake_put
#define SDL_GetAudioStreamDevice fake_device
#include "../src/audio_out.cpp"
namespace hostui {
bool get(const char *, std::string &s) {
    s = saved;
    return has_saved;
}
void set(const char *key, const std::string &value) {
    assert(!strcmp(key, "audioSpeakers"));
    written = value;
}
} // namespace hostui
namespace mods {
bool fast_forward_mute() { return false; }
} // namespace mods
void log_msg(const char *, ...) {}
int main(int argc, char **argv) {
    assert(argc == 2);
    std::string mode = argv[1];
    capacity = mode == "stereo-device" ? 2 : 6;
    reject_layout = mode == "layout-failure";
    reject_start = mode == "start-failure";
    opened_stereo = mode == "opened-stereo";
    has_saved = mode != "default-stereo";
    const bool wants_surround = mode != "default-stereo" && mode != "override-stereo";
    unsetenv("WWHD_NO_AUDIO");
    unsetenv("WWHD_AUDIO_DUMP");
    setenv("WWHD_AUDIO_VOLUME", "1", 1);
    unsetenv("WWHD_AUDIO_SPEAKERS");
    if (mode == "override-stereo")
        setenv("WWHD_AUDIO_SPEAKERS", "stereo", 1);
    audio::init();
    int n = audio::channels();
    assert(n == configured);
    assert(n == ((!wants_surround || capacity < 6 || reject_layout || reject_start || opened_stereo) ? 2 : 6));
    assert(audio::surround_fallback() == (wants_surround && n == 2));
    assert(audio::requested_surround() == wants_surround);
    audio::set_requested_surround(!wants_surround);
    assert(audio::requested_surround() != wants_surround && audio::channels() == n);
    assert(written == (wants_surround ? "stereo" : "surround"));
    int16_t samples[144 * 6]{};
    for (int i = 0; i < 144; ++i)
        for (int ch = 0; ch < n; ++ch)
            samples[i * n + ch] = int16_t(1000 * (ch + 1));
    audio::push(samples, 144);
    callback(nullptr, reinterpret_cast<SDL_AudioStream *>(1), 144 * n * 2, 0);
    assert(received.size() == size_t(144 * n) && !memcmp(samples, received.data(), 144 * n * 2));
    capacity = 2;
    if (n == 6) {
        received.clear();
        callback(nullptr, reinterpret_cast<SDL_AudioStream *>(1), 144 * n * 2, 0);
        for (auto s : received)
            assert(s == 0);
        assert(audio::output_device_changed());
    }
}
