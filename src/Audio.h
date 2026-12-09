// XAudio2 audio with every sound synthesised at start-up (no asset files):
// gunshots with canyon echoes, hooves, wildlife, ambience loops and a
// plucked-guitar (Karplus-Strong) western score.
#pragma once
#include "Common.h"

enum Sfx {
    SFX_REVOLVER, SFX_RIFLE, SFX_SHOT_FAR, SFX_RICOCHET, SFX_WHIZ, SFX_RELOAD, SFX_COCK, SFX_EMPTY,
    SFX_HOOF, SFX_STEP, SFX_WHINNY, SFX_SNORT, SFX_WOLF_HOWL, SFX_WOLF_SNARL, SFX_BISON, SFX_EAGLE, SFX_BIRD1, SFX_BIRD2,
    SFX_UI_CLICK, SFX_UI_MOVE, SFX_CHIME, SFX_CASH, SFX_VISTA, SFX_DEATH, SFX_HIT, SFX_HURT, SFX_SKIN, SFX_WHISTLE,
    SFX_SPLASH, SFX_THUNDER, SFX_GRUNT, SFX_DOOR, SFX_COUNT
};
enum Loop { LOOP_WIND, LOOP_WATER, LOOP_CRICKETS, LOOP_RAIN, LOOP_FIRE, LOOP_COUNT };
enum Music { MUSIC_NONE = -1, MUSIC_CALM = 0, MUSIC_TENSION = 1, MUSIC_TITLE = 2, MUSIC_COUNT = 3 };

class Audio {
public:
    bool Init();
    void Shutdown();
    void Update(float dt, const Vec3& listener, const Vec3& right);
    void Play(Sfx s, float volume = 1, float pitch = 1);                       // 2D
    void Play3D(Sfx s, const Vec3& pos, float volume = 1, float pitch = 1, float refDist = 12);
    void SetLoop(Loop l, float volume);
    void SetMusic(Music m);
    float master = 0.9f, sfx = 1.0f, music = 0.55f, ambience = 0.8f;
    bool ok = false;
private:
    struct Buf { std::vector<short> pcm; };
    void Generate();
    Buf bufs[SFX_COUNT];
    Buf loops[LOOP_COUNT];
    Buf musics[MUSIC_COUNT];
    float loopVol[LOOP_COUNT] = {}, loopCur[LOOP_COUNT] = {};
    float musicCur[MUSIC_COUNT] = {};
    Music musicWant = MUSIC_NONE;
    Vec3 lis, lisRight{1, 0, 0};
};
extern Audio g_audio;
