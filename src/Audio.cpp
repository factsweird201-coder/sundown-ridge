#include "Audio.h"
#ifdef __EMSCRIPTEN__
extern "C" {   // web/platform.js (Web Audio)
void sr_audio_init();
void sr_audio_buffer(int id, const short* pcm, int samples, int rate);
void sr_audio_play(int id, float vol, float pitch, float pan);
void sr_audio_loop(int id, float vol);
}
#else
#include <xaudio2.h>
#include <thread>
#endif

Audio g_audio;

namespace {
const int SR = 22050;
#ifndef __EMSCRIPTEN__
IXAudio2* s_xa = nullptr;
IXAudio2MasteringVoice* s_master = nullptr;
UINT32 s_outCh = 2;
struct Voice { IXAudio2SourceVoice* v = nullptr; };
std::vector<Voice> s_pool;
IXAudio2SourceVoice* s_loop[LOOP_COUNT] = {};
IXAudio2SourceVoice* s_music[MUSIC_COUNT] = {};
std::thread s_genThread;
#endif
volatile bool s_genDone = false;

// ---------------------------------------------------------------- synthesis helpers
struct Synth {
    std::vector<float> s;
    Rng rng{12345};
    explicit Synth(float seconds) : s((size_t)(seconds * SR), 0.0f) {}
    float N() { return rng.F() * 2 - 1; }
    size_t Len() const { return s.size(); }
};

void Normalize(std::vector<float>& s, float peak) {
    float m = 1e-6f;
    for (float v : s) m = std::max(m, fabsf(v));
    for (float& v : s) v *= peak / m;
}

std::vector<short> ToPcm(const std::vector<float>& s) {
    std::vector<short> o(s.size());
    for (size_t i = 0; i < s.size(); i++) o[i] = (short)(Clamp(s[i], -1, 1) * 32000);
    return o;
}

// one-pole lowpass in place
void LowPass(std::vector<float>& s, float cutoff) {
    float a = 1 - expf(-TAU * cutoff / SR), y = 0;
    for (float& v : s) { y += a * (v - y); v = y; }
}
void HighPass(std::vector<float>& s, float cutoff) {
    float a = 1 - expf(-TAU * cutoff / SR), y = 0;
    for (float& v : s) { y += a * (v - y); v -= y; }
}

// Simple Schroeder reverb (4 combs + 2 allpass), wet mix
void Reverb(std::vector<float>& s, float wet, float room) {
    const int combLen[4] = {1116, 1188, 1277, 1356}, apLen[2] = {556, 441};
    std::vector<float> out(s.size(), 0);
    for (int c = 0; c < 4; c++) {
        int L = combLen[c] * SR / 44100;
        std::vector<float> buf(L, 0); int idx = 0; float lp = 0;
        for (size_t i = 0; i < s.size(); i++) {
            float y = buf[idx];
            lp = y * 0.6f + lp * 0.4f;
            buf[idx] = s[i] + lp * room;
            out[i] += y * 0.25f;
            idx = (idx + 1) % L;
        }
    }
    for (int a = 0; a < 2; a++) {
        int L = apLen[a] * SR / 44100;
        std::vector<float> buf(L, 0); int idx = 0;
        for (size_t i = 0; i < out.size(); i++) {
            float b = buf[idx], y = -out[i] + b;
            buf[idx] = out[i] + b * 0.5f;
            out[i] = y;
            idx = (idx + 1) % L;
        }
    }
    for (size_t i = 0; i < s.size(); i++) s[i] = s[i] * (1 - wet * 0.5f) + out[i] * wet;
}

// Karplus-Strong plucked string added into dst at t0.
void Pluck(std::vector<float>& dst, float t0, float freq, float amp, float decay = 0.996f, float bright = 0.5f, Rng* rng = nullptr) {
    static Rng localRng(99);
    Rng& r = rng ? *rng : localRng;
    int N = std::max(2, (int)(SR / freq));
    std::vector<float> buf(N);
    for (auto& b : buf) b = (r.F() * 2 - 1);
    // soften the excitation a little (pick position / brightness)
    for (int k = 0; k < 2; k++) for (int i = 1; i < N; i++) buf[i] = Lerp(buf[i], buf[i - 1], 1 - bright);
    size_t start = (size_t)(t0 * SR);
    int idx = 0;
    float env = 1;
    for (size_t i = start; i < dst.size() && env > 0.0005f; i++) {
        float a = buf[idx], b = buf[(idx + 1) % N];
        float y = (a + b) * 0.5f * decay;
        buf[idx] = y;
        idx = (idx + 1) % N;
        dst[i] += a * amp * std::min(1.0f, (i - start) / 30.0f);
        env *= 0.99999f;
        if (fabsf(a) < 1e-5f && i - start > (size_t)SR) break;
    }
}

float NoteHz(int midi) { return 440.0f * powf(2.0f, (midi - 69) / 12.0f); }

std::vector<float> Gunshot(float body, float tail, float pitch, u32 seed) {
    Synth sy(2.6f); sy.rng = Rng(seed);
    auto& s = sy.s;
    for (size_t i = 0; i < s.size(); i++) {
        float t = (float)i / SR;
        float crack = sy.N() * expf(-t * 90.0f / pitch);
        float boom = sinf(TAU * (55 * pitch) * t * (1 - t * 0.4f)) * expf(-t * 14.0f) * body;
        float rumble = sy.N() * expf(-t * 4.5f) * 0.25f * tail;
        s[i] = crack * 0.9f + boom + rumble;
    }
    std::vector<float> lp = s; LowPass(lp, 900);
    for (size_t i = 0; i < s.size(); i++) {
        float t = (float)i / SR;
        s[i] = Lerp(s[i], lp[i], Saturate(t * 12.0f));
    }
    // echoes off distant hills
    std::vector<float> e = s; LowPass(e, 500);
    float delays[3] = {0.31f, 0.67f, 1.12f}, gains[3] = {0.35f, 0.22f, 0.12f};
    for (int k = 0; k < 3; k++) {
        size_t d = (size_t)(delays[k] * SR * (0.9f + 0.2f * (seed % 7) / 7.0f));
        for (size_t i = 0; i + d < s.size(); i++) s[i + d] += e[i] * gains[k] * tail;
    }
    Normalize(s, 0.95f);
    return s;
}
}  // namespace

// ---------------------------------------------------------------- generation
void Audio::Generate() {
    Rng rng(777);
    auto put = [&](Sfx id, std::vector<float> s, float peak = 0.9f) { Normalize(s, peak); bufs[id].pcm = ToPcm(s); };

    put(SFX_REVOLVER, Gunshot(0.7f, 1.0f, 1.0f, 1));
    put(SFX_RIFLE, Gunshot(1.0f, 1.3f, 0.75f, 2));
    {   // distant shot: muffled pop with long echo
        auto s = Gunshot(0.5f, 1.4f, 0.9f, 3); LowPass(s, 350); put(SFX_SHOT_FAR, s, 0.6f);
    }
    {   // ricochet: descending whine
        Synth sy(0.7f);
        float ph = 0;
        for (size_t i = 0; i < sy.Len(); i++) {
            float t = (float)i / SR, f = 3200 * expf(-t * 2.2f) + 600;
            ph += TAU * f / SR;
            sy.s[i] = (sinf(ph) * 0.6f + sy.N() * 0.2f) * expf(-t * 5) * Saturate(t * 200);
        }
        put(SFX_RICOCHET, sy.s, 0.5f);
    }
    {   // whiz: filtered noise doppler
        Synth sy(0.35f);
        for (size_t i = 0; i < sy.Len(); i++) { float t = (float)i / SR; sy.s[i] = sy.N() * expf(-powf((t - 0.12f) * 18, 2)); }
        HighPass(sy.s, 1500); put(SFX_WHIZ, sy.s, 0.4f);
    }
    auto click = [&](float f, float len, float noise) {
        Synth sy(len);
        for (size_t i = 0; i < sy.Len(); i++) { float t = (float)i / SR; sy.s[i] = (sinf(TAU * f * t) * 0.6f + sy.N() * noise) * expf(-t * 120); }
        return sy.s;
    };
    {   // reload: several clicks + spin
        Synth sy(1.6f);
        float times[] = {0.0f, 0.25f, 0.55f, 0.75f, 0.95f, 1.15f, 1.4f};
        for (float t0 : times) { auto c = click(rng.Range(1800, 2600), 0.05f, 0.7f); for (size_t i = 0; i < c.size(); i++) sy.s[(size_t)(t0 * SR) + i] += c[i]; }
        put(SFX_RELOAD, sy.s, 0.45f);
    }
    {   auto c = click(1400, 0.12f, 0.8f); auto c2 = click(2100, 0.06f, 0.6f); c.resize(SR / 4); for (size_t i = 0; i < c2.size(); i++) c[i + SR / 12] += c2[i]; put(SFX_COCK, c, 0.45f); }
    put(SFX_EMPTY, click(2600, 0.05f, 0.3f), 0.35f);
    {   // hoof: dull thud
        Synth sy(0.25f);
        for (size_t i = 0; i < sy.Len(); i++) { float t = (float)i / SR; sy.s[i] = sinf(TAU * (95 - t * 120) * t) * expf(-t * 30) + sy.N() * expf(-t * 90) * 0.35f; }
        LowPass(sy.s, 1200); put(SFX_HOOF, sy.s, 0.6f);
    }
    {   // footstep on grass/dirt
        Synth sy(0.18f);
        for (size_t i = 0; i < sy.Len(); i++) { float t = (float)i / SR; sy.s[i] = sy.N() * expf(-t * 35) * (1 - expf(-t * 400)); }
        LowPass(sy.s, 2200); HighPass(sy.s, 200); put(SFX_STEP, sy.s, 0.35f);
    }
    {   // whinny
        Synth sy(1.4f);
        float ph = 0;
        for (size_t i = 0; i < sy.Len(); i++) {
            float t = (float)i / SR;
            float f = 520 + 380 * sinf(Saturate(t / 1.3f) * PI) - t * 120 + sinf(t * TAU * 11) * 40 * Saturate(t * 2);
            ph += TAU * f / SR;
            float saw = fmodf(ph / TAU, 1.0f) * 2 - 1;
            sy.s[i] = saw * Saturate(t * 20) * Saturate((1.4f - t) * 3) * (0.7f + 0.3f * sinf(t * TAU * 22));
        }
        LowPass(sy.s, 1800); LowPass(sy.s, 2500); Reverb(sy.s, 0.2f, 0.7f);
        put(SFX_WHINNY, sy.s, 0.55f);
    }
    {   // snort
        Synth sy(0.5f);
        for (size_t i = 0; i < sy.Len(); i++) { float t = (float)i / SR; sy.s[i] = sy.N() * expf(-t * 7) * Saturate(t * 30) * (0.6f + 0.4f * sinf(t * TAU * 30)); }
        LowPass(sy.s, 900); put(SFX_SNORT, sy.s, 0.4f);
    }
    {   // wolf howl
        Synth sy(3.6f);
        float ph = 0;
        for (size_t i = 0; i < sy.Len(); i++) {
            float t = (float)i / SR;
            float f = 380 + 260 * SmoothStep(0, 0.7f, t) - 120 * SmoothStep(1.8f, 3.4f, t) + sinf(t * TAU * 5.5f) * 9;
            ph += TAU * f / SR;
            sy.s[i] = (sinf(ph) + 0.25f * sinf(ph * 2) + sy.N() * 0.03f) * Saturate(t * 3) * Saturate((3.5f - t) * 1.5f);
        }
        Reverb(sy.s, 0.5f, 0.84f);
        put(SFX_WOLF_HOWL, sy.s, 0.5f);
    }
    {   // snarl
        Synth sy(0.7f);
        for (size_t i = 0; i < sy.Len(); i++) { float t = (float)i / SR; sy.s[i] = sy.N() * (0.5f + 0.5f * sinf(t * TAU * 38)) * Saturate(t * 20) * expf(-t * 3); }
        LowPass(sy.s, 700); put(SFX_WOLF_SNARL, sy.s, 0.6f);
    }
    {   // bison grunt
        Synth sy(1.0f);
        float ph = 0;
        for (size_t i = 0; i < sy.Len(); i++) {
            float t = (float)i / SR; ph += TAU * (70 - t * 15) / SR;
            float saw = fmodf(ph / TAU, 1.0f) * 2 - 1;
            sy.s[i] = (saw * 0.7f + sy.N() * 0.3f) * Saturate(t * 10) * expf(-t * 2.5f);
        }
        LowPass(sy.s, 400); put(SFX_BISON, sy.s, 0.6f);
    }
    {   // eagle cry
        Synth sy(1.2f);
        float ph = 0;
        for (size_t i = 0; i < sy.Len(); i++) {
            float t = (float)i / SR;
            float seg = fmodf(t, 0.4f);
            float f = 2300 - seg * 1800;
            ph += TAU * f / SR;
            sy.s[i] = sinf(ph + 2.5f * sinf(ph * 0.5f)) * expf(-seg * 6) * Saturate(seg * 40) * (t < 1.15f ? 1.0f : 0.0f);
        }
        Reverb(sy.s, 0.45f, 0.8f); put(SFX_EAGLE, sy.s, 0.35f);
    }
    for (int b = 0; b < 2; b++) {   // songbird chirps
        Synth sy(0.9f);
        float ph = 0;
        int notes = 3 + b * 3;
        for (size_t i = 0; i < sy.Len(); i++) {
            float t = (float)i / SR;
            int n = (int)(t / (0.9f / notes));
            float lt = fmodf(t, 0.9f / notes);
            float f = (b ? 4200 : 3300) + sinf(n * 2.1f) * 600 + lt * (b ? -6000 : 9000);
            ph += TAU * f / SR;
            sy.s[i] = sinf(ph) * expf(-lt * 30) * Saturate(lt * 300);
        }
        put(b ? SFX_BIRD2 : SFX_BIRD1, sy.s, 0.22f);
    }
    {   Synth sy(0.06f); for (size_t i = 0; i < sy.Len(); i++) { float t = (float)i / SR; sy.s[i] = sinf(TAU * 1800 * t) * expf(-t * 90); } put(SFX_UI_CLICK, sy.s, 0.3f); }
    {   Synth sy(0.05f); for (size_t i = 0; i < sy.Len(); i++) { float t = (float)i / SR; sy.s[i] = sinf(TAU * 1100 * t) * expf(-t * 110); } put(SFX_UI_MOVE, sy.s, 0.18f); }
    {   // chime
        Synth sy(1.2f);
        for (size_t i = 0; i < sy.Len(); i++) {
            float t = (float)i / SR;
            sy.s[i] = (sinf(TAU * 880 * t) + 0.6f * sinf(TAU * 1320 * t) * Saturate((t - 0.12f) * 100)) * expf(-t * 3.5f);
        }
        put(SFX_CHIME, sy.s, 0.35f);
    }
    {   // cash register: bell + drawer rattle
        Synth sy(1.0f);
        for (size_t i = 0; i < sy.Len(); i++) {
            float t = (float)i / SR;
            sy.s[i] = (sinf(TAU * 2093 * t) * 0.6f + sinf(TAU * 3136 * t) * 0.3f) * expf(-t * 4) + sy.N() * 0.25f * expf(-powf((t - 0.25f) * 14, 2));
        }
        put(SFX_CASH, sy.s, 0.4f);
    }
    {   // vista: strummed A major chord with shimmer
        Synth sy(4.5f);
        int chord[] = {45, 52, 57, 61, 64, 69};
        for (int i = 0; i < 6; i++) Pluck(sy.s, 0.05f + i * 0.045f, NoteHz(chord[i]), 0.5f, 0.9985f, 0.6f, &sy.rng);
        int top[] = {76, 81};
        for (int i = 0; i < 2; i++) Pluck(sy.s, 0.9f + i * 0.35f, NoteHz(top[i]), 0.35f, 0.998f, 0.7f, &sy.rng);
        Reverb(sy.s, 0.45f, 0.86f);
        put(SFX_VISTA, sy.s, 0.6f);
    }
    {   // death sting: low descending notes
        Synth sy(4.0f);
        int notes[] = {52, 50, 48, 45};
        for (int i = 0; i < 4; i++) Pluck(sy.s, i * 0.55f, NoteHz(notes[i] - 12), 0.7f, 0.9985f, 0.35f, &sy.rng);
        Reverb(sy.s, 0.55f, 0.88f);
        put(SFX_DEATH, sy.s, 0.6f);
    }
    {   Synth sy(0.12f); for (size_t i = 0; i < sy.Len(); i++) { float t = (float)i / SR; sy.s[i] = (sy.N() * 0.6f + sinf(TAU * 160 * t)) * expf(-t * 40); } LowPass(sy.s, 1500); put(SFX_HIT, sy.s, 0.5f); }
    {   // hurt grunt
        Synth sy(0.4f);
        float ph = 0;
        for (size_t i = 0; i < sy.Len(); i++) {
            float t = (float)i / SR; ph += TAU * (140 - t * 80) / SR;
            float saw = fmodf(ph / TAU, 1.0f) * 2 - 1;
            sy.s[i] = (saw * 0.6f + sy.N() * 0.2f) * Saturate(t * 40) * expf(-t * 8);
        }
        LowPass(sy.s, 900);
        put(SFX_HURT, sy.s, 0.5f);
        put(SFX_GRUNT, sy.s, 0.4f);
    }
    {   Synth sy(0.8f); for (size_t i = 0; i < sy.Len(); i++) { float t = (float)i / SR; sy.s[i] = sy.N() * Saturate(sinf(t * TAU * 6)) * expf(-t * 2); } LowPass(sy.s, 1600); put(SFX_SKIN, sy.s, 0.35f); }
    {   // whistle (two-tone call for the horse)
        Synth sy(0.9f);
        float ph = 0;
        for (size_t i = 0; i < sy.Len(); i++) {
            float t = (float)i / SR;
            float f = t < 0.35f ? 1500 + t * 1200 : 2400 - (t - 0.35f) * 900;
            ph += TAU * f / SR;
            sy.s[i] = (sinf(ph) + sy.N() * 0.05f) * Saturate(t * 30) * Saturate((0.85f - t) * 10) * (t > 0.32f && t < 0.4f ? 0.2f : 1.0f);
        }
        put(SFX_WHISTLE, sy.s, 0.4f);
    }
    {   Synth sy(0.8f); for (size_t i = 0; i < sy.Len(); i++) { float t = (float)i / SR; sy.s[i] = sy.N() * expf(-t * 6) * Saturate(t * 50); } LowPass(sy.s, 2500); put(SFX_SPLASH, sy.s, 0.4f); }
    {   // thunder
        Synth sy(6.0f);
        for (size_t i = 0; i < sy.Len(); i++) { float t = (float)i / SR; sy.s[i] = sy.N() * (expf(-t * 0.8f) * (0.6f + 0.4f * sinf(t * 3.1f) * sinf(t * 7.3f))) * Saturate(t * 4); }
        LowPass(sy.s, 160); LowPass(sy.s, 200); put(SFX_THUNDER, sy.s, 0.8f);
    }
    {   Synth sy(0.3f); for (size_t i = 0; i < sy.Len(); i++) { float t = (float)i / SR; sy.s[i] = (sy.N() * 0.5f + sinf(TAU * 90 * t)) * expf(-t * 18); } LowPass(sy.s, 800); put(SFX_DOOR, sy.s, 0.4f); }

    // ---------------- ambience loops (made seamless by crossfading the tail into the head)
    auto seamless = [](std::vector<float>& s, float fadeSec) {
        size_t F = (size_t)(fadeSec * SR);
        if (F * 2 >= s.size()) return;
        size_t L = s.size() - F;
        for (size_t i = 0; i < F; i++) { float a = (float)i / F; s[i] = s[i] * a + s[L + i] * (1 - a); }
        s.resize(L);
    };
    {   // wind: brown noise with slowly moving resonance
        Synth sy(14.0f);
        float b = 0, ph = 0;
        for (size_t i = 0; i < sy.Len(); i++) {
            float t = (float)i / SR;
            b = b * 0.995f + sy.N() * 0.05f;
            ph += 0.0001f;
            sy.s[i] = b * (0.55f + 0.45f * sinf(t * 0.7f) * sinf(t * 0.23f + 1));
        }
        std::vector<float> hiss = sy.s; HighPass(hiss, 600);
        for (size_t i = 0; i < sy.Len(); i++) sy.s[i] += hiss[i] * 0.3f;
        seamless(sy.s, 2.0f); Normalize(sy.s, 0.6f); loops[LOOP_WIND].pcm = ToPcm(sy.s);
    }
    {   // water: babbling
        Synth sy(9.0f);
        for (size_t i = 0; i < sy.Len(); i++) sy.s[i] = sy.N();
        LowPass(sy.s, 1400); HighPass(sy.s, 250);
        Rng r2(5);
        for (int k = 0; k < 400; k++) {   // bubbles
            size_t st = (size_t)(r2.F() * (sy.Len() - SR / 10));
            float f = r2.Range(500, 1400);
            for (size_t i = 0; i < (size_t)(SR / 20); i++) { float t = (float)i / SR; sy.s[st + i] += sinf(TAU * f * (1 + t * 8) * t) * expf(-t * 70) * 0.5f; }
        }
        seamless(sy.s, 1.0f); Normalize(sy.s, 0.5f); loops[LOOP_WATER].pcm = ToPcm(sy.s);
    }
    {   // crickets
        Synth sy(7.0f);
        Rng r2(9);
        for (int c = 0; c < 3; c++) {
            float f = 4300 + c * 400, period = 0.42f + c * 0.13f, off = r2.F();
            for (size_t i = 0; i < sy.Len(); i++) {
                float t = (float)i / SR + off;
                float ph = fmodf(t, period) / period;
                float chirp = ph < 0.3f ? (sinf(ph / 0.3f * PI * 6) > 0 ? 1.0f : 0.0f) : 0.0f;
                sy.s[i] += sinf(TAU * f * t) * chirp * (0.35f + 0.15f * c);
            }
        }
        Reverb(sy.s, 0.3f, 0.8f);
        seamless(sy.s, 0.5f); Normalize(sy.s, 0.35f); loops[LOOP_CRICKETS].pcm = ToPcm(sy.s);
    }
    {   Synth sy(6.0f); for (size_t i = 0; i < sy.Len(); i++) sy.s[i] = sy.N(); HighPass(sy.s, 900); LowPass(sy.s, 5000);
        seamless(sy.s, 0.5f); Normalize(sy.s, 0.4f); loops[LOOP_RAIN].pcm = ToPcm(sy.s); }
    {   // campfire crackle
        Synth sy(5.0f);
        for (size_t i = 0; i < sy.Len(); i++) sy.s[i] = sy.N() * 0.15f;
        LowPass(sy.s, 600);
        Rng r2(3);
        for (int k = 0; k < 160; k++) {
            size_t st = (size_t)(r2.F() * (sy.Len() - 400));
            float a = r2.Range(0.3f, 1.0f);
            for (int i = 0; i < 300; i++) sy.s[st + i] += r2.Range(-1, 1) * a * expf(-i / 40.0f);
        }
        seamless(sy.s, 0.3f); Normalize(sy.s, 0.4f); loops[LOOP_FIRE].pcm = ToPcm(sy.s);
    }

    // ---------------- music: plucked guitar travis picking, lonely whistle melody
    auto compose = [&](int bars, float bpm, const std::vector<std::vector<int>>& prog, bool tension, bool whistle, u32 seed) {
        float beat = 60.0f / bpm;
        float len = bars * 4 * beat + 4.0f;
        Synth sy(len); sy.rng = Rng(seed);
        Rng r2(seed + 1);
        for (int bar = 0; bar < bars; bar++) {
            const std::vector<int>& ch = prog[bar % prog.size()];
            float t0 = bar * 4 * beat;
            if (!tension) {
                // travis pattern: bass on 1 and 3 (alternating), treble on offbeats
                int pattern[8] = {0, 3, 1, 4, 0, 3, 2, 5};
                for (int e = 0; e < 8; e++) {
                    int idx = pattern[e] % (int)ch.size();
                    float amp = (e % 2 == 0) ? 0.55f : 0.32f;
                    float swing = (e % 2) ? beat * 0.08f : 0;
                    if (r2.F() < 0.08f && e > 0) continue;   // human-ish gaps
                    Pluck(sy.s, t0 + e * beat * 0.5f + swing, NoteHz(ch[idx]), amp, 0.9975f, e % 2 ? 0.55f : 0.35f, &sy.rng);
                }
            } else {
                // tension: tremolo picking on the low strings + tom hits
                for (int e = 0; e < 16; e++) Pluck(sy.s, t0 + e * beat * 0.25f, NoteHz(ch[e % 2 == 0 ? 0 : 1]), e % 4 == 0 ? 0.55f : 0.3f, 0.994f, 0.4f, &sy.rng);
                for (int b = 0; b < 4; b++) {
                    if (b == 1 || b == 3 || r2.F() < 0.3f) {
                        size_t st = (size_t)((t0 + b * beat) * SR);
                        for (size_t i = 0; i < (size_t)(SR * 0.4f) && st + i < sy.Len(); i++) {
                            float t = (float)i / SR;
                            sy.s[st + i] += (sinf(TAU * (90 - t * 60) * t) * 0.6f + sy.rng.Range(-1, 1) * 0.15f) * expf(-t * 9);
                        }
                    }
                }
            }
            // whistle melody every other phrase
            if (whistle && (bar / 4) % 2 == 1) {
                int scale[] = {57, 60, 62, 64, 67, 69, 72};
                float nt = t0;
                while (nt < t0 + 4 * beat - 0.1f) {
                    float dur = beat * (r2.F() < 0.5f ? 1.0f : 2.0f);
                    if (r2.F() < 0.25f) { nt += dur; continue; }
                    int note = scale[r2.Int(0, 6)] + 12;
                    float f = NoteHz(note), ph = 0;
                    size_t st = (size_t)(nt * SR), n = (size_t)(dur * SR);
                    for (size_t i = 0; i < n && st + i < sy.Len(); i++) {
                        float t = (float)i / SR;
                        float vib = 1 + 0.008f * sinf(TAU * 5.5f * t) * Saturate(t * 3);
                        ph += TAU * f * vib / SR;
                        float env = Saturate(t * 12) * Saturate((dur - t) * 6);
                        sy.s[st + i] += (sinf(ph) * 0.9f + sy.rng.Range(-1, 1) * 0.04f) * env * 0.22f;
                    }
                    nt += dur;
                }
            }
        }
        LowPass(sy.s, 5500);
        Reverb(sy.s, 0.4f, 0.85f);
        // fade end into start
        size_t F = (size_t)(3.0f * SR);
        size_t L = sy.Len() - F;
        for (size_t i = 0; i < F; i++) { float a = (float)i / F; sy.s[i] = sy.s[i] * a + sy.s[L + i] * (1 - a); }
        sy.s.resize(L);
        Normalize(sy.s, 0.7f);
        return ToPcm(sy.s);
    };
    // A minor / western: Am - Dm - E7 - Am - F - C - E7 - Am (MIDI notes per chord: bass ... treble)
    std::vector<std::vector<int>> calm = {{45, 52, 57, 60, 64, 69}, {50, 57, 62, 65, 69, 74}, {40, 52, 56, 59, 62, 68}, {45, 52, 57, 60, 64, 69},
                                          {41, 53, 57, 60, 65, 69}, {48, 52, 55, 60, 64, 67}, {40, 52, 56, 59, 62, 68}, {45, 52, 57, 60, 64, 69}};
    musics[MUSIC_CALM].pcm = compose(32, 72, calm, false, true, 41);
    std::vector<std::vector<int>> tense = {{40, 47}, {40, 46}, {43, 47}, {41, 46}};
    musics[MUSIC_TENSION].pcm = compose(16, 104, tense, true, false, 43);
    std::vector<std::vector<int>> title = {{45, 52, 57, 60, 64, 69}, {41, 53, 57, 60, 65, 69}, {48, 52, 55, 60, 64, 67}, {40, 52, 56, 59, 62, 68}};
    musics[MUSIC_TITLE].pcm = compose(16, 62, title, false, true, 47);
}

#ifdef __EMSCRIPTEN__
bool Audio::Init() {
    sr_audio_init();
    double t0 = GetTickCount();
    Generate();
    LOG("Audio synthesis: %.0f ms", GetTickCount() - t0);
    for (int i = 0; i < SFX_COUNT; i++) if (!bufs[i].pcm.empty()) sr_audio_buffer(i, bufs[i].pcm.data(), (int)bufs[i].pcm.size(), SR);
    for (int i = 0; i < LOOP_COUNT; i++) if (!loops[i].pcm.empty()) sr_audio_buffer(100 + i, loops[i].pcm.data(), (int)loops[i].pcm.size(), SR);
    for (int i = 0; i < MUSIC_COUNT; i++) if (!musics[i].pcm.empty()) sr_audio_buffer(200 + i, musics[i].pcm.data(), (int)musics[i].pcm.size(), SR);
    ok = true;
    return true;
}
void Audio::Shutdown() { ok = false; }
static void PlayId(int id, float vol, float pitch, float pan) {
    if (vol <= 0.002f) return;
    sr_audio_play(id, vol, Clamp(pitch, 0.25f, 3.9f), Clamp(pan, -1.0f, 1.0f));
}
#else
bool Audio::Init() {
    typedef HRESULT(WINAPI * PFN)(IXAudio2**, UINT32, XAUDIO2_PROCESSOR);
    const char* dlls[] = {"xaudio2_9.dll", "xaudio2_8.dll"};
    PFN create = nullptr;
    for (auto d : dlls)
        if (HMODULE m = LoadLibraryA(d)) { create = (PFN)GetProcAddress(m, "XAudio2Create"); if (create) { LOG("Audio: %s", d); break; } }
    if (!create) { LOG("Audio: XAudio2 not available"); return false; }
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (FAILED(create(&s_xa, 0, XAUDIO2_DEFAULT_PROCESSOR))) { LOG("XAudio2Create failed"); return false; }
    if (FAILED(s_xa->CreateMasteringVoice(&s_master))) { LOG("CreateMasteringVoice failed"); return false; }
    XAUDIO2_VOICE_DETAILS vd; s_master->GetVoiceDetails(&vd);
    s_outCh = vd.InputChannels;
    double t0 = GetTickCount();
    Generate();
    LOG("Audio synthesis: %.0f ms", GetTickCount() - t0);
    WAVEFORMATEX wf{};
    wf.wFormatTag = WAVE_FORMAT_PCM; wf.nChannels = 1; wf.nSamplesPerSec = SR; wf.wBitsPerSample = 16;
    wf.nBlockAlign = 2; wf.nAvgBytesPerSec = SR * 2;
    for (int i = 0; i < 40; i++) {
        Voice v;
        if (SUCCEEDED(s_xa->CreateSourceVoice(&v.v, &wf, 0, 4.0f))) s_pool.push_back(v);
    }
    auto startLoop = [&](IXAudio2SourceVoice** out, const std::vector<short>& pcm) {
        if (pcm.empty() || FAILED(s_xa->CreateSourceVoice(out, &wf, 0, 2.0f))) return;
        XAUDIO2_BUFFER b{};
        b.AudioBytes = (UINT32)(pcm.size() * 2); b.pAudioData = (const BYTE*)pcm.data(); b.LoopCount = XAUDIO2_LOOP_INFINITE;
        (*out)->SubmitSourceBuffer(&b);
        (*out)->SetVolume(0);
        (*out)->Start(0);
    };
    for (int i = 0; i < LOOP_COUNT; i++) startLoop(&s_loop[i], loops[i].pcm);
    for (int i = 0; i < MUSIC_COUNT; i++) startLoop(&s_music[i], musics[i].pcm);
    ok = true;
    return true;
}

void Audio::Shutdown() {
    if (!s_xa) return;
    s_xa->StopEngine();
    for (auto& v : s_pool) if (v.v) v.v->DestroyVoice();
    for (auto* v : s_loop) if (v) v->DestroyVoice();
    for (auto* v : s_music) if (v) v->DestroyVoice();
    if (s_master) s_master->DestroyVoice();
    s_xa->Release(); s_xa = nullptr;
    ok = false;
}

static void SetPan(IXAudio2SourceVoice* v, float pan) {
    float m[8] = {};
    float l = sqrtf(Saturate(0.5f - pan * 0.5f)), r = sqrtf(Saturate(0.5f + pan * 0.5f));
    if (s_outCh >= 2) { m[0] = l; m[1] = r; for (UINT32 i = 2; i < s_outCh && i < 8; i++) m[i] = 0; }
    else m[0] = 1;
    v->SetOutputMatrix(s_master, 1, s_outCh, m);
}

static void PlayBuf(const std::vector<short>& pcm, float vol, float pitch, float pan) {
    if (!s_xa || pcm.empty() || vol <= 0.002f) return;
    for (auto& v : s_pool) {
        XAUDIO2_VOICE_STATE st; v.v->GetState(&st, XAUDIO2_VOICE_NOSAMPLESPLAYED);
        if (st.BuffersQueued > 0) continue;
        XAUDIO2_BUFFER b{};
        b.AudioBytes = (UINT32)(pcm.size() * 2); b.pAudioData = (const BYTE*)pcm.data(); b.Flags = XAUDIO2_END_OF_STREAM;
        v.v->Stop(0);
        v.v->FlushSourceBuffers();
        v.v->SubmitSourceBuffer(&b);
        v.v->SetVolume(vol);
        v.v->SetFrequencyRatio(Clamp(pitch, 0.25f, 3.9f));
        SetPan(v.v, pan);
        v.v->Start(0);
        return;
    }
}

#endif

void Audio::Play(Sfx s, float volume, float pitch) {
    if (!ok) return;
#ifdef __EMSCRIPTEN__
    PlayId(s, volume * sfx * master, pitch, 0);
#else
    PlayBuf(bufs[s].pcm, volume * sfx * master, pitch, 0);
#endif
}

void Audio::Play3D(Sfx s, const Vec3& pos, float volume, float pitch, float refDist) {
    if (!ok) return;
    Vec3 d = pos - lis;
    float dist = Length(d);
    float att = refDist / std::max(refDist, dist);
    att *= att > 0.02f ? 1.0f : 0.0f;
    float pan = dist > 0.5f ? Dot(d / dist, lisRight) * 0.85f : 0;
#ifdef __EMSCRIPTEN__
    PlayId(s, volume * att * sfx * master, pitch, pan);
#else
    PlayBuf(bufs[s].pcm, volume * att * sfx * master, pitch, pan);
#endif
}

void Audio::SetLoop(Loop l, float v) { loopVol[l] = v; }
void Audio::SetMusic(Music m) { musicWant = m; }

void Audio::Update(float dt, const Vec3& listener, const Vec3& right) {
    lis = listener; lisRight = right;
    if (!ok) return;
    for (int i = 0; i < LOOP_COUNT; i++) {
        loopCur[i] = Approach(loopCur[i], loopVol[i], 2.0f, dt);
#ifdef __EMSCRIPTEN__
        sr_audio_loop(100 + i, loopCur[i] * ambience * master);
#else
        if (s_loop[i]) s_loop[i]->SetVolume(loopCur[i] * ambience * master);
#endif
    }
    for (int i = 0; i < MUSIC_COUNT; i++) {
        float target = (musicWant == i) ? 1.0f : 0.0f;
        musicCur[i] = Approach(musicCur[i], target, target > musicCur[i] ? 0.5f : 0.8f, dt);
#ifdef __EMSCRIPTEN__
        sr_audio_loop(200 + i, musicCur[i] * music * master);
#else
        if (s_music[i]) s_music[i]->SetVolume(musicCur[i] * music * master);
#endif
    }
}
