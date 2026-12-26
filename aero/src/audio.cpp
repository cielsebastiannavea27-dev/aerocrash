#define MINIAUDIO_IMPLEMENTATION
#include <miniaudio.h>
#include <algorithm>
#include <cmath>
#include "audio.hpp"

namespace ac {
static void mix(ma_device* d, void* out, const void*, ma_uint32 frames) {
    Audio& a = *static_cast<Audio*>(d->pUserData);
    static float t = 0, low = 0, rumble = 0;
    static unsigned seed = 1;
    static int hit[4]{-1, -1, -1, -1};
    static size_t pos[4]{};
    static float level[4]{};
    static int voice = 0, gap = 0;
    gap -= int(frames);
    if (const float b = a.boom.exchange(0); b > 0 && gap <= 0) { // recorded-style impact, chosen by strength
        seed = seed * 1664525u + 1013904223u;
        hit[voice] = b > .55f ? int((seed >> 16) % 4) : 4 + int((seed >> 16) % 3);
        pos[voice] = 0;
        level[voice] = .45f + .55f * std::min(b, 1.0f);
        voice = (voice + 1) % 4;
        gap = 9000; // no machine-gun repeats
    }
    static int clip = -1;
    static size_t at = 0;
    if (clip < 0) { clip = a.request.exchange(-1); at = 0; }
    float* o = static_cast<float*>(out);
    for (ma_uint32 i = 0; i < frames; ++i) {
        seed = seed * 1664525u + 1013904223u;
        const float noise = float(seed >> 16) / 32768.0f - 1.0f, e = a.engine;
        t += 1.0f / 48000.0f;
        low += (noise - low) * 0.06f;
        rumble += (noise - rumble) * 0.008f;
        float s = rumble * (0.3f + e * 1.6f) + low * (e * 0.25f + a.wind * 0.3f);
        s += (std::sin(6.2832f * std::fmod(t * (90 + 420 * e), 1.0f)) * 0.04f +
              std::sin(6.2832f * std::fmod(t * (900 + 2200 * e), 1.0f)) * 0.012f) * e;
        for (int k = 0; k < 4; ++k)
            if (hit[k] >= 0) {
                if (pos[k] < a.crashes[hit[k]].size()) s += a.crashes[hit[k]][pos[k]++] * level[k];
                else hit[k] = -1;
            }
        static unsigned grit = 1;
        static float grind = 0;
        grit ^= grit << 13; grit ^= grit >> 17; grit ^= grit << 5;
        grind += .25f * ((grit % 2000) / 1000.0f - 1.0f - grind);
        s += grind * a.scrape * (grit % 97 < 3 ? 1.8f : .55f); // grinding metal with sharp ticks
        static float ding = 0, buzz = 0, clock = 0;
        clock += 1.0f / 48000.0f; if (clock > 8.0f) clock = 0;
        ding += 6.2832f * 1180.0f / 48000.0f; if (ding > 6.2832f) ding -= 6.2832f;
        buzz += 6.2832f * 320.0f / 48000.0f; if (buzz > 6.2832f) buzz -= 6.2832f;
        s += std::sin(ding) * std::exp(-9.0f * std::fmod(clock, .25f)) * a.bell * .25f;          // fire bell
        s += (std::sin(buzz) > 0 ? .1f : -.1f) * a.horn * (std::fmod(clock, .8f) < .5f ? 1.0f : 0); // gear horn
        static float wail = 0;
        wail += 6.2832f * (750.0f + 420.0f * std::sin(6.2832f * std::fmod(t * .32f, 1.0f))) / 48000.0f;
        if (wail > 6.2832f) wail -= 6.2832f;
        s += std::tanh(3 * std::sin(wail)) * a.siren * 0.14f;
        if (clip >= 0) {
            if (at < a.clips[clip].size()) s += a.clips[clip][at++] * 0.9f;
            else clip = -1;
        }
        if (a.cockpit) { // randomised flight-deck noise: hiss, mains hum, switch clicks, stray beeps
            static float click = 0, beep = 0, pitch = 900;
            if (seed % 90001 == 0) click = 0.5f;
            if (seed % 250007 == 0) { beep = 0.25f; pitch = 500.0f + float(seed % 1400); }
            s += noise * 0.012f + low * 0.12f + std::sin(6.2832f * std::fmod(t * 400, 1.0f)) * 0.008f + noise * click +
                 std::sin(6.2832f * std::fmod(t * pitch, 1.0f)) * beep * 0.3f;
            click *= 0.992f;
            beep *= 0.99985f;
        }
        o[i] = std::tanh(s);
    }
}
void Audio::load(const std::string& folder) {
    for (int i = 0; i < 7; ++i) {
        ma_decoder_config c = ma_decoder_config_init(ma_format_f32, 1, 48000);
        ma_uint64 n = 0;
        void* data = nullptr;
        crashes[i].clear();
        if (ma_decode_file((folder + "../crash/" + std::to_string(i) + ".wav").c_str(), &c, &n, &data) != MA_SUCCESS) continue;
        crashes[i].assign(static_cast<float*>(data), static_cast<float*>(data) + n);
        ma_free(data, nullptr);
    }
    const char* names[7] = {"stall", "pullup", "sink", "terrain", "bank", "overspeed", "master"};
    for (int i = 0; i < 7; ++i) {
        ma_decoder_config c = ma_decoder_config_init(ma_format_f32, 1, 48000);
        ma_uint64 n = 0;
        void* data = nullptr;
        clips[i].clear();
        if (ma_decode_file((folder + names[i] + ".wav").c_str(), &c, &n, &data) != MA_SUCCESS) continue;
        clips[i].assign(static_cast<float*>(data), static_cast<float*>(data) + n);
        ma_free(data, nullptr);
    }
}
bool Audio::start() {
    ma_device_config c = ma_device_config_init(ma_device_type_playback);
    c.playback.format = ma_format_f32;
    c.playback.channels = 1;
    c.sampleRate = 48000;
    c.dataCallback = mix;
    c.pUserData = this;
    auto* d = new ma_device;
    if (ma_device_init(nullptr, &c, d) != MA_SUCCESS) { delete d; return false; }
    device = d;
    return ma_device_start(d) == MA_SUCCESS;
}
void Audio::stop() {
    if (auto* d = static_cast<ma_device*>(device)) { ma_device_uninit(d); delete d; device = nullptr; }
}
}
