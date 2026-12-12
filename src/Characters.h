// Procedurally animated people, horses and wildlife built from tinted parts.
#pragma once
#include "Renderer.h"

struct HitSphere { Vec3 c; float r; int part; };   // part: 0 body, 1 head, 2 limb

struct Outfit {
    Vec3 skin{0.42f, 0.27f, 0.19f}, shirt{0.55f, 0.50f, 0.42f}, pants{0.22f, 0.20f, 0.24f};
    Vec3 coat{0.30f, 0.20f, 0.12f}, hat{0.25f, 0.18f, 0.12f}, bandana{0.5f, 0.1f, 0.08f}, boots{0.12f, 0.08f, 0.06f};
    Vec3 hair{0.10f, 0.07f, 0.05f};
    bool hasCoat = true, hasBandana = false, hasHat = true, beard = false;
    bool hasVest = false;   // waistcoat over the shirt when there's no coat (realistic bodies)
    Vec3 vest{0.16f, 0.13f, 0.11f};
    int hatStyle = 0;   // 0 cowboy, 1 bowler, 2 flat-brim
    int shirtType = 0;  // 0 cotton, 1 plaid flannel, 2 wool
    int coatType = 0;   // 0 waxed canvas duster, 1 leather, 2 wool with sheepskin collar
    int pantsType = 0;  // 0 wool, 1 denim
    float stubble = 0.5f;
    Vec3 collar{0.62f, 0.55f, 0.44f};
    float bulk = 1.0f;  // body width
    int body = -1;      // realistic body model (Characters::kBodies), -1 = procedural only
};

struct HumanPose {
    Vec3 pos;
    float yaw = 0;
    float walkPhase = 0, speed = 0;
    bool aiming = false;
    float aimPitch = 0, aimYaw = 0;   // aim yaw relative to body
    bool riding = false;
    float rideBounce = 0;
    float death = 0;                  // 0 alive .. 1 lying down
    int weapon = 0;                   // 0 none (holstered), 1 revolver, 2 rifle
    float recoil = 0;
    bool sitting = false;
    float wave = 0;                   // greeting wave 0..1
    float handsUp = 0;                // held up: both hands raised 0..1
    float crouch = 0;
    // animation extras (all 0 = off)
    float lean = 0;                   // bank into turns (radians, + leans right)
    float air = 0;                    // airborne tuck 0..1
    float land = 0;                   // landing compression 0..1
    float reload = 0;                 // reload progress 0..1 (0 = not reloading)
    float hurt = 0, hurtSide = 1;     // flinch 0..1 and which side was hit
    float talk = 0;                   // conversational gestures 0..1
    float look = 0, lookPitch = 0;    // head turn toward something (relative yaw)
    float swim = 0;                   // swimming 0..1
    float seed = 0;                   // per-character variation
    float deathSide = 1;              // which way the body rolls as it falls
};

struct HorseLook { Vec3 coat{0.35f, 0.20f, 0.11f}, mane{0.08f, 0.05f, 0.04f}, socks{0.85f, 0.82f, 0.75f}; bool socksOn = false; bool blaze = false; };

struct QuadPose {
    Vec3 pos;
    float yaw = 0, pitch = 0, roll = 0;
    float phase = 0, speed = 0;
    float headLow = 0;       // grazing
    float death = 0;
    bool saddled = false;
    float rear = 0;
};

enum Species { SP_HORSE, SP_DEER, SP_BISON, SP_WOLF, SP_ELK };

class Characters {
public:
    static constexpr int kBodies = 6;           // drifter, townsman, elder, rancher, outlaw, woman
    static constexpr float kSkinDist = 90.0f;   // realistic body within this distance, procedural beyond
    bool HasBody(int b) const { return b >= 0 && b < kBodies && rig[b].model >= 0; }
    void BuildMeshes(Renderer& r);
    // Returns the rider hip transform when called for a horse (saddle frame).
    void DrawHuman(Renderer& r, const HumanPose& p, const Outfit& o, float flash, std::vector<HitSphere>* hits, float dist, const Mat4* rideFrame = nullptr);
    Mat4 DrawQuadruped(Renderer& r, Species sp, const QuadPose& p, const HorseLook& look, float flash, std::vector<HitSphere>* hits, float dist, bool antlers);
    void DrawBird(Renderer& r, const Vec3& pos, const Vec3& dir, float flap, float size, const Vec3& color, float dist);
    Vec3 MuzzlePos(const HumanPose& p, const Mat4* rideFrame = nullptr) const;
private:
    struct HumanMeshes {
        int thigh = -1, shin = -1, boot = -1, pelvis = -1, torso = -1, coat = -1, tailL = -1, tailR = -1, belt = -1, gunbelt = -1, gunbeltBrass = -1, holster = -1, pouch = -1;
        int upperArm = -1, forearm = -1, handOpen[2] = {-1, -1}, fist[2] = {-1, -1}, neck = -1, head = -1, eyes = -1, hair = -1, beard = -1, bandana = -1, neckerchief = -1;
        int hatCowboy = -1, hatBowler = -1, hatFlat = -1, collar = -1;
    } H;
    struct QuadMeshes {
        int body = -1, neck = -1, head = -1, upperF = -1, upperH = -1, lowerF = -1, lowerH = -1, foot = -1, hoof = -1;
        int tail1 = -1, tail2 = -1, mane = -1, extra = -1, bridle = -1;
        float ulF = 0.5f, ulH = 0.5f, ll = 0.5f, tailDock = 0.25f, hindRest = 0.4f;
        Vec3 antlerPos, bitPos;
    } Q[5];
    int revolver = -1, rifle = -1, saddle = -1, rein = -1, birdBody = -1, birdWing[2] = {-1, -1};
    // realistic skinned bodies (data/chars/*.chr), driven by the procedural joint angles
    struct SkinRig {
        int model = -1;
        int pelvis = -1, spine = -1, neck = -1, head = -1;
        int thigh[2] = {-1, -1}, calf[2] = {-1, -1}, foot[2] = {-1, -1}, upper[2] = {-1, -1}, lower[2] = {-1, -1}, hand[2] = {-1, -1};
        std::vector<int> order;                 // parents before children
        std::vector<int> curlSide;              // finger bones: 0 left, 1 right, -1 not a finger
        std::vector<Vec3> curlAxis;             // knuckle axis (bind space)
        std::vector<float> curlRelax, curlHold; // per-joint curl (radians): hanging loose / closed on a grip
        std::vector<Mat4> restQ;                // bind-space correction: fingers drawn together, thumb in beside the index
        Vec3 thighMid;
    };
    SkinRig rig[8];
    // realistic horse (data/chars/horse.chr, tools/make_horse.py): baked clips blended from the pose
    struct HorseRig {
        int model = -1;
        int idle = -1, idle2 = -1, eat = -1, walk = -1, gallop = -1, death = -1, stop = -1;
        float rearTime = 0;                     // frame of the stop clip with the head highest
        float eatA = 0, eatB = 0;               // muzzle-down stretch of the eat clip
        SkinMarker seat, horn, bit[2], withers, croup, belly, muzzle, poll;
    } horseRig;
    Mat4 DrawHorseSkinned(Renderer& r, const QuadPose& p, const HorseLook& look, float flash, std::vector<HitSphere>* hits, float dist);
    void LoadSkinnedBodies(Renderer& r);
    void LoadHorse(Renderer& r);
    void BuildHuman(Renderer& r);
    void BuildGear(Renderer& r);
    void BuildQuad(Renderer& r, Species sp);
    int antler = -1;
};
extern Characters g_chars;
