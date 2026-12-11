// The frontier: procedural terrain (mountains, plains, badlands, lake, river),
// biomes, roads, vegetation/rock placement, town and points of interest.
#pragma once
#include "Interiors.h"
#include "Common.h"

constexpr float kWorldSize = 9216.0f;    // extent of the height field (m)
constexpr float kPlayHalf = 3400.0f;     // playable area is [-kPlayHalf, kPlayHalf]^2 (you can roam 250 m past it)
constexpr int kHeightRes = 2560;         // ~3.6 m per texel
constexpr int kBiomeRes = 1280;
constexpr int kMapRes = 1024;           // parchment map texture
constexpr float kWaterLevel = 62.0f;

class Renderer;
struct Camera;

enum PropKind : u8 { PK_TREE, PK_ROCK, PK_BUSH, PK_BUILDING, PK_SMALL, PK_CAMP };

struct Prop {
    int mesh = -1, lodMesh = -1;
    Vec3 pos;
    float yaw = 0, scale = 1;
    Vec3 tint{1, 1, 1};
    float collide = 0;       // collision radius (0 = none)
    Vec2 box;                // if box.x > 0: oriented box collision (half extents x,z in local space)
    float height = 6;        // collision height above pos.y
    float material = 0, wind = 0, emissive = 0;
    float drawDist = 1400;
    float bound = 5;         // bounding radius (scaled)
    PropKind kind = PK_TREE;
    Mat4 world;
};

struct Place {
    std::string name;
    Vec3 pos;
    float radius = 60;
    int type = 0;            // 0 town, 1 camp, 2 vista, 3 homestead, 4 landmark
    bool discovered = false;
    float viewYaw = 0;       // vistas: best viewing direction
};

struct RoadSegment { Vec2 a, b; };

// a walk-in building (layout in Interiors.h); pos = foundation base centre, yaw as its prop
struct Interior { Vec3 pos; float yaw = 0, w = 0, d = 0, h = 0, fz = 0, ceil = 3.6f; int type = 0, prop = -1, town = -1; InteriorShape s; bool noStaff = false; };

// a settlement: Harlow's Rest is towns[0]; the street runs along A = (cos yaw, 0, -sin yaw) through the centre
struct Town {
    std::string name, store, saloon, hotel;   // and what their businesses are called
    Vec3 center; float yaw = 0, radius = 175, halfLen = 130;
    Vec3 board, stable;                       // bounty board and livery (shop spots)
    int theme = 0;                            // 0 prairie, 1 desert mining, 2 mountain, 3 river, 4 snowbound, 5 adobe plaza
    float street = 9.0f;                      // half-width of the main street (the plaza in an adobe town)
};

class World {
public:
    void Generate(u32 seed, const std::function<void(float, const char*)>& progress);
    float Height(float x, float z) const;
    Vec3 Normal(float x, float z) const;
    Vec4 Biome(float x, float z) const;      // r desert, g forest, b meadow, a road
    float GroundHeight(float x, float z) const { return std::max(Height(x, z), kWaterLevel); }
    bool InWater(float x, float z, float depth = 0.6f) const { return Height(x, z) < kWaterLevel - depth; }
    bool Raycast(const Vec3& o, const Vec3& d, float maxT, float& t) const;
    // Pushes a circle out of solid props; returns true if it moved.
    bool Collide(Vec3& pos, float radius) const;
    // Line of sight through props (trees/rocks/buildings), terrain included.
    bool LineOfSight(const Vec3& a, const Vec3& b) const;
    float RaycastProps(const Vec3& o, const Vec3& d, float maxT, int* hitProp) const;
    void DrawProps(Renderer& r, const Camera& cam, float treeDist);
    void BuildMeshes(Renderer& r);           // registers prop meshes
    const Place* NearestPlace(const Vec3& p, int type, float maxDist) const;
    // walkable height: terrain, or a building's floor / porch deck
    float FloorHeight(float x, float z) const;
    // index of the interior whose walls contain p (margin grows the box), or -1
    int InteriorAt(const Vec3& p, float margin = 0) const;
    Vec2 InteriorLocal(int i, const Vec3& p) const;           // world -> building-local (x, z)
    Vec3 InteriorPoint(int i, float lx, float lz) const;      // building-local -> world, on the floor
    std::vector<Interior> interiors;

    std::vector<float> height;               // kHeightRes^2
    std::vector<u32> biome;                  // kBiomeRes^2 RGBA8
    std::vector<Prop> props;
    std::vector<Place> places;
    std::vector<RoadSegment> roads;
    std::vector<u32> mapPixels;              // 512^2 parchment map
    Vec3 townCenter, spawnPoint;
    float townYaw = 0;
    std::vector<Town> towns;
    Vec3 TownAt(int t, float along, float side) const;       // a point on a town's street grid, on the ground
    int TownOf(const Vec3& p, float extra = 0) const;        // which town p is in, or -1
    int NearestTown(const Vec3& p) const;
    u32 seed = 1;
    std::vector<Vec2> passPath;              // the high road from Elk Pass over the Sawtooth to Whitepine
    Vec3 tannerCabin, wreckPos;              // the prologue: Mose Tanner's cabin and the Express coach wreck below the saddle
    float tannerYaw = 0, wreckYaw = 0, roadYawAtWreck = 0;
    int tannerInterior = -1;
    Vec2 PassPoint(float t) const;           // a point along it, t in 0..1 by length
    float passLength = 1;
    int wreckProp0 = -1, wreckProp1 = -1;    // the wreck's props [first, last)
    float TreeLine(float x, float z) const;  // highest ground trees grow on here
    float SnowLine(float x, float z) const { (void)x; return 520 - 640 * Saturate((z - 1250) / 1000) + snowLift; }   // as SnowLineAt (common.hlsli)
    float snowLift = 0;                      // spring raises the snow line (m); the shaders get it in worldInfo.x

    // mesh ids
    struct {
        int pine[3], pineLod, aspen[2], aspenLod, oak[3], oakLod[3], deadTree, cactus, shrub, juniper, rock[4], log, grassTuft;
        int saloon, store, sheriff, hotel, house[2], barn, church, waterTower, windmillBase, windmillBlades, stable;
        int bank, boardwalk, hitchPost, barrel, crate, lamp, wagon, fence, tent, campfire, cabin, cairn, flag, signpost, bounty;
        int bigRock, mesa, trough, well, bench, coach, coachBody, coachWheelBig, coachWheelSmall;
        // town landmarks: each town's trade, in timber and iron (WorldMeshes.cpp, BuildLandmarkMeshes)
        int headframe, hoistHouse, oreBin, rails, oreCart, tailings;          // Copper Gulch, Whitepine: the mine
        int sawmill, lumber, logDeck, sawdust;                                // Elk Pass: the sawmill
        int elevator, dock, ferry;                                            // Riverbend: grain elevator, ferry landing
        int chute;                                                            // Sweetwater: the stockyard's loading chute
        int adobeSaloon, adobeStore, adobeSheriff, adobeHotel, adobeHouse[2], mission;   // Bitter Springs
    } m{};
    int windmillPropIndex = -1;

private:
    void GenerateHeight(Rng& rng);
    void Erode(const std::vector<float>& mask);
    void CarveRiverAndRoads(Rng& rng);
    void ComputeBiomes();
    void PlaceTown(Rng& rng);
    void PlaceSmallTown(Rng& rng, int t);
    void PlaceLandmarks(Rng& rng, int t);   // the town's trade: mine, sawmill, elevator, stockyard, mission
    void AddCollider(const Vec3& origin, float yaw, float lx, float lz, float hx, float hz, float height);   // invisible solid box
    void BuildLandmarkMeshes(Renderer& r);
    void ChooseTownSites();
    int curTown = -1;   // set while a town is being built: walk-ins get tagged with it
    void PlacePlaces(Rng& rng);
    void PlaceVegetation(Rng& rng);
    void PlaceHighRoad(Rng& rng);
    void BuildMap();
    void AddProp(Prop p);
    void AddWalkIn(Prop pr, int type, float w, float d, float h);   // a building you can go into: shell, colliders, Interior
    void AddOpenShed(const Prop& pr);                               // the livery's open-fronted stable
    void ClearGround(const Vec3& p, float yaw, float hw, float hd);
    void IndexProps();
    float RawHeight(int x, int z) const { return height[(size_t)Clamp((float)z, 0, kHeightRes - 1) * kHeightRes + (size_t)Clamp((float)x, 0, kHeightRes - 1)]; }
    float RoadDistance(float x, float z) const;
    void FlattenArea(const Vec3& c, float r, float falloff, float h);

    // spatial grid for props
    static constexpr float kCell = 64.0f;
    static constexpr int kGrid = (int)(kWorldSize / kCell);
    std::vector<std::vector<int>> grid;
    std::vector<Vec2> riverPath, canyonPath;
    // roads bucketed by 64 m cell, so RoadDistance (exact below 64 m) stays cheap on the big map
    static constexpr float kRoadCell = 64.0f;
    static constexpr int kRoadGrid = (int)(kWorldSize / kRoadCell);
    std::vector<std::vector<int>> roadGrid;
    void IndexRoads();
};
extern World g_world;
