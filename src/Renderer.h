// Scene renderer: sky LUT, cascaded shadows, planar water reflection, terrain,
// instanced meshes, GPU grass, water, particles, god rays, bloom, cinematic
// composite, FXAA and the UI batch.
#pragma once
#include "Gfx.h"
#include "Mesh.h"

struct Camera {
    Vec3 pos{0, 50, 0};
    float yaw = 0, pitch = 0, roll = 0;
    float fov = 60.0f * PI / 180.0f;
    float zNear = 0.25f, zFar = 9000.0f;
    Mat4 view, proj, viewProj, invViewProj;
    Vec3 fwd, right, up;
    Vec4 planes[6];
    void Update(float aspect);
    void LookAt(const Vec3& eye, const Vec3& target);
    bool SphereVisible(const Vec3& c, float r) const;
    // projects world -> pixel coordinates; returns false if behind
    bool Project(const Vec3& p, float w, float h, Vec2& out) const;
};

struct Environment {
    float timeOfDay = 17.6f;     // hours 0..24
    int day = 1;
    float cloudCover = 0.35f, cloudTarget = 0.35f;
    float wind = 0.6f, gust = 0;
    float rain = 0, rainTarget = 0;
    float snow = 0;              // snow falling where the camera is (set by the game each frame)
    float fogDensity = 0.00022f;
    float cloudScroll = 0, windPhase = 0;
    // derived
    Vec3 sunDir, moonDir, sunColor, skyAmbient, groundAmbient;
    float night = 0, sunIntensity = 20, moonIntensity = 0, exposure = 1;
    Vec2 windDir{0.8f, 0.6f};
    void Update(float dt, float timeScale, bool weatherChanges);
    void Recompute();
    const char* ClockString() const;
};

struct GfxSettings {
    float renderScale = 1.0f;
    int shadowQuality = 2;        // 0 off, 1 low (1024), 2 high (2048)
    float shadowDistance = 260;
    int grassDensity = 2;         // 0 off, 1 low, 2 med, 3 high
    bool reflections = true;
    bool godRays = true;
    bool volumetricClouds = true;
    bool bloom = true;
    bool fxaa = true;             // anti-aliasing on: temporal AA (the name is kept for old settings files)
    bool ao = true;               // screen-space ambient occlusion
    bool vsync = true;
    float treeDistance = 1400;
    float hairDetail = 1.0f;      // strand hair: share of hairs drawn and how far out strands replace the shells
    float fovDeg = 62;
};

struct PostParams {
    float bloom = 0.06f, vignette = 0.55f, grain = 0.025f, letterbox = 0;
    float saturation = 1.0f, contrast = 1.16f, warmth = 0.18f, godRays = 0.65f;
    float damage = 0, steady = 0, fade = 0, exposureOffset = 0;
};

struct InstanceData { Vec4 r0, r1, r2, color, params; };
struct ParticleGPU { Vec4 posSize, color, dirLen, params; };
struct UiVertex { Vec2 pos, uv; u32 color; float mode; };

enum Material { MAT_DEFAULT = 0, MAT_FOLIAGE = 1, MAT_WOOD = 2, MAT_SKIN = 3, MAT_METAL = 4, MAT_ROCK = 6, MAT_COAT = 7,
                MAT_CLOTH = 8, MAT_LEATHER = 9, MAT_HAIR = 10, MAT_FELT = 11, MAT_FUR = 12, MAT_FACE = 13, MAT_BUILDING = 14, MAT_EYE = 15 };
// cloth variants (added to MAT_CLOTH) and building sub-materials (vertex alpha)
constexpr float CLOTH_COTTON = 0.0f, CLOTH_PLAID = 0.2f, CLOTH_WOOL = 0.4f, CLOTH_DENIM = 0.6f, CLOTH_CANVAS = 0.8f;
constexpr float BM_PLASTER = 0.58f;   // adobe / lime plaster (procedural in mesh.hlsl, k == 9)
constexpr float BM_CLAPBOARD = 0.64f, BM_BOARDS = 0.68f, BM_SHINGLE = 0.72f, BM_TIN = 0.76f, BM_TRIM = 0.80f, BM_DECK = 0.84f, BM_STONE = 0.88f, BM_SIGN = 0.92f, BM_GLASS = 1.0f;

// Skinned characters (tools/make_humans.py -> data/chars/*.chr)
struct SkinVertex { Vec3 pos, nrm; Vec2 uv; Vec4 tan; u8 j[4], w[4]; };   // 56 bytes
enum SkinKind { SK_SKIN = 0, SK_EYE = 1, SK_HAIR = 2, SK_CLOTH = 3, SK_LEATHER = 4, SK_TEETH = 5, SK_COAT = 6, SK_METAL = 7 };
enum SkinSlot { SS_BODY = 0, SS_TOP = 1, SS_BOTTOM = 2, SS_FEET = 3, SS_HAIR = 4, SS_BROWS = 5, SS_EYES = 6, SS_COAT = 7, SS_COUNT = 8 };
struct SkinMaterial { u32 kind; int texA, texB; float rough; u32 flags; float avgLuma = 0.5f; };
struct SkinSubmesh { u32 material, first, count; };
struct SkinBone { std::string name; int parent; Vec3 head; };
// Baked clips (version 2 files, tools/make_horse.py): per frame and bone, the skinning transform from the bind
// pose to the posed model as a quaternion (x, y, z, w) and a translation, 7 floats.
struct SkinClip { std::string name; u32 frames = 0; float fps = 30; bool loop = true; std::vector<float> data;
                  float Duration() const { return frames > 1 ? (loop ? frames : frames - 1) / fps : 0.0f; } };
struct SkinMarker { std::string name; int bone; Vec3 pos; };   // bind-pose point carried by a bone
struct SkinPose {                                               // a blend of clips, ready to become a palette
    std::vector<Vec4> q; std::vector<Vec3> t; float wsum = 0;
    void Reset(size_t bones) { q.assign(bones, Vec4(0, 0, 0, 0)); t.assign(bones, Vec3(0)); wsum = 0; }
    void Add(const SkinClip& c, float time, float w);
    Mat4 Bone(size_t b) const;                                  // normalised blended transform (row-vector Mat4)
};
struct SkinModel {
    std::string name;
    std::vector<SkinBone> bones;
    std::vector<Texture> tex;
    std::vector<SkinMaterial> mats;
    std::vector<SkinSubmesh> subs;
    GpuBuffer vb, ib;
    Vec3 bmin, bmax;
    float headTop = 1.75f;          // skull top (m above the feet, bind pose)
    Vec3 crown;                     // centre of the skull top (hat seat)
    float headWidth = 0.16f;        // skull width just above the ears
    Vec3 hipCenter; float hipHalfW = 0.18f, hipHalfD = 0.12f;   // outer surface of the clothes at belt height
    std::vector<SkinClip> clips;
    std::vector<SkinMarker> markers;
    bool hasStrands[8] = {};        // per slot: strand hair (version 3), drawn instead of that slot's shells up close
    int Bone(const char* n) const { for (size_t i = 0; i < bones.size(); i++) if (bones[i].name == n) return (int)i; return -1; }
    int Clip(const char* n) const { for (size_t i = 0; i < clips.size(); i++) if (clips[i].name == n) return (int)i; return -1; }
    const SkinMarker* Marker(const char* n) const { for (auto& m : markers) if (m.name == n) return &m; return nullptr; }
};
struct SkinDrawOpts {
    Vec4 tint[SS_COUNT];            // rgb, a = how strongly to re-dye that slot
    float fabric[SS_COUNT] = {};    // woven-cloth pattern per slot (skin.hlsl Fabric: 10s shirts, 20s trousers, 30s coats)
    float flash = 0;
    bool shadow = true, reflect = true;
    u32 variant = 0;                // materials tagged with variant bits draw only for their variant
    u32 hideSlots = 0;              // bit per SkinSlot to leave out (e.g. the saddle)
    bool hatOn = false;             // under a hat the hair's shells (standing off the scalp) would poke through the crown
    Vec3 center; float radius = 0;  // culling sphere; 0 = around the pelvis bone
};

struct DrawOpts {
    Vec3 tint{1, 1, 1};
    float emissive = 0;
    float material = 0;
    float wind = 0;
    float flash = 0;
    float fade = 1;
    bool shadow = true;
    bool reflect = true;
};

class World;

class Renderer {
public:
    void Init();
    void Shutdown();
    void OnResize();
    int AddMesh(const MeshBuilder& mb, const char* name);
    void FinalizeMeshes();          // upload all meshes added so far
    const GpuMesh& Mesh(int id) const { return meshes[id]; }

    void SetWorld(World* w);        // uploads height/biome textures
    void BeginFrame(const Camera& cam, const Environment& env);
    void Draw(int mesh, const Mat4& world, const DrawOpts& o = DrawOpts());
    void AddLight(const Vec3& pos, float radius, const Vec3& color, int zone = 0);
    // skinned characters: palette = one world matrix per bone (row-vector convention, bind pose -> world)
    int LoadSkinModel(const char* path);
    int SkinModelCount() const { return (int)skinModels.size(); }
    const SkinModel& SkinModelAt(int id) const { return skinModels[id]; }
    void DrawSkinned(int model, const Mat4* palette, const SkinDrawOpts& o);
    int skinDebug = 0;              // --skin-debug N: 1 = skip skinned shadows+reflections, 2 = skip skinned drawing
    void AddParticle(const ParticleGPU& p, bool additive);
    void Render();
    void RequestScreenshot() { screenshotRequested = true; }
    Vec4 indoorA, indoorB;   // set by the game each frame (indoorB.x <= 0: none)
    Vec4 indoorC, indoorD;   // doorway half width/top, side window count/spacing | window half width, y0, y1
    float exposureMul = 1;   // eye adaptation on top of the sky-driven exposure (indoors)
    float hairAuto = 1.0f;   // automatic strand-hair thinning when the frame rate drops (first thing to go)
    float dynScale = 1.0f;   // dynamic-resolution factor on top of settings.renderScale (browser build)
    void AfterPresent();            // writes a pending screenshot
    void RenderUiOnly(const Vec3& clear);   // loading screens: clear + UI batch only

    // UI batch (pixel coordinates)
    void UiQuad(float x, float y, float w, float h, float u0, float v0, float u1, float v1, u32 color, float mode);
    void UiQuadRotated(float cx, float cy, float w, float h, float angle, float u0, float v0, float u1, float v1, u32 color, float mode);
    Texture fontTex, mapTex;
    std::vector<UiVertex> uiVerts;
    Vec4 uiMask{0, 0, 0, 0};       // circle clip for UI mode 4 (minimap)

    GfxSettings settings;
    PostParams post;
    bool drawUi = true;
    World* world = nullptr;
    Camera cam;
    Environment env;
    std::string lastScreenshot;
    float lastScreenshotTime = -100;
    int stats_instances = 0, stats_draws = 0, stats_patches = 0;

private:
    struct MeshBucket { std::vector<InstanceData> all, casters, reflect; std::vector<float> casterRadius; };
    void CreateTargets();
    void DestroyTargets();
    void BuildPipelines();
    void BuildTerrainPatches(const Vec3& eye, bool frustum, std::vector<Vec4>& out, float lodScale, float maxDist);
    void ComputeCascades();
    void WriteFrameCB(void* dst, const Mat4& viewProj, const Mat4& invVP, const Vec3& camPos, float reflectFlag);
    void DrawTerrain(const std::vector<Vec4>& patches, bool shadow);
    void DrawMeshes(int pass, int cascade);   // pass 0 main, 1 shadow, 2 reflection
    void DrawSkinnedPass(int pass, int cascade);
    void DrawFullscreen(ID3D12PipelineState* pso, const u32* srvs, u32 n, const Vec4* dp, u32 ndp);
    void SaveScreenshot();
    void DrawUi();

    ID3D12RootSignature* rootSig = nullptr;
    // pipelines
    ID3D12PipelineState *psoSkyLut = 0, *psoSky = 0, *psoSkyRefl = 0, *psoTerrain = 0, *psoTerrainRefl = 0, *psoTerrainShadow = 0;
    ID3D12PipelineState *psoMesh = 0, *psoMeshRefl = 0, *psoMeshShadow = 0, *psoGrass = 0, *psoWater = 0;
    ID3D12PipelineState *psoPartAdd = 0, *psoPartAlpha = 0, *psoBloomDown = 0, *psoBloomDownLdr = 0, *psoBloomUp = 0, *psoGodRays = 0;
    ID3D12PipelineState *psoComposite = 0, *psoFxaa = 0, *psoCopy = 0, *psoUi = 0;
    ID3D12PipelineState *psoSkin = 0, *psoSkin2 = 0, *psoSkinRefl = 0, *psoSkinRefl2 = 0, *psoSkinShadow = 0;

    // render targets
    Texture hdr, depth, reflColor, reflDepth, skyLut, shadowMap, ldr, godRays;
    Texture cloudA[2], cloudD[2];       // half-res cloud in-scatter/transmittance and distances, ping-pong history
    int cloudCur = 0; bool cloudHistory = false; Mat4 prevViewProj;
    // temporal AA + ambient occlusion
    Texture taaHist[2], aoRaw;
    int taaCur = 0; bool taaValid = false; u32 frameIdx = 0; Vec2 taaJitter{0, 0};
    Mat4 taaPrevVP; Vec3 taaPrevPos;
    ID3D12PipelineState *psoTaa = 0, *psoAo = 0, *psoAoApply = 0;
    Texture cloudRaw;                   // this frame's noisy raymarch before the temporal resolve
    ID3D12PipelineState *psoClouds = 0, *psoCloudComp = 0, *psoCloudResolve = 0;
    Texture bloom[6];
    int bloomLevels = 0;
    u32 sceneW = 0, sceneH = 0, shadowSize = 0;
public:
    u32 SceneW() const { return sceneW; }
    u32 SceneH() const { return sceneH; }
private:

    // static textures
    Texture heightTex, biomeTex, noiseTex, cloudNoise;
    void BuildCloudNoise();
    void BuildFoliageTexture();   // Foliage.cpp
    Texture foliageTex;
    Texture matTexA, matTexB;      // photoscanned building materials (texture arrays), t9/t10
    Texture whiteTex, flatNrmTex;  // defaults for the per-draw character maps in t11/t12
    void LoadMaterialTextures();

    // geometry
    std::vector<GpuMesh> meshes;
    MeshBuilder pendingAll;
    std::vector<std::pair<u32, u32>> pendingRanges;
    GpuBuffer vbAll, ibAll;
    u32 vbCount = 0, ibCount = 0;
    std::vector<Vertex> cpuVerts; std::vector<u32> cpuIdx;
    GpuBuffer patchVB, patchIB; u32 patchIndexCount = 0;
    GpuBuffer grassVB, grassIB, flowerVB, flowerIB; u32 grassIndexCount = 0, flowerIndexCount = 0;
    GpuBuffer waterVB, waterIB; u32 waterIndexCount = 0;

    // skinned characters
    std::vector<SkinModel> skinModels;
    struct SkinDraw { int model; u32 palette; SkinDrawOpts o; Vec3 center; };
    std::vector<SkinDraw> skinDraws;
    std::vector<Vec4> skinPalettes;   // 3 rows per bone
    u32 paletteSrv = kInvalid;        // t13: this frame's palettes as Buffer<float4>
    void UploadSkinPalettes();

    // per-frame lists
    std::vector<MeshBucket> buckets;
    std::vector<Vec4> lights;   // pos+radius, color
    std::vector<ParticleGPU> partAdd, partAlpha;
    std::vector<Vec4> patchesMain, patchesShadow;
    Mat4 cascadeVP[3];
    float cascadeFar[3] = {20, 75, 260};
    Vec3 cascadeCenter[3]; float cascadeRadius[3];
    Mat4 reflViewProj;
    D3D12_GPU_VIRTUAL_ADDRESS frameCB = 0, reflFrameCB = 0;
    D3D12_GPU_DESCRIPTOR_HANDLE sceneTable{}, reflTable{};
    bool screenshotRequested = false;
    ID3D12Resource* shotReadback = nullptr;
    u64 shotFence = 0; u32 shotW = 0, shotH = 0, shotPitch = 0; int shotPending = 0;
};
extern Renderer g_renderer;
