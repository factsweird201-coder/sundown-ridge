// Walk-in interiors for the false-front buildings on Main Street. One layout table per building type
// drives the furniture meshes (WorldMeshes.cpp), the collision boxes (WorldGen.cpp), the lamps and the
// people inside (GameWorld.cpp), so they always agree.
// Building-local frame: x across the frontage, z from the street front (-d/2, where the door is) to the
// back wall (+d/2), y up from the foundation base. Yaw 0 faces +z.
#pragma once
#include "Common.h"
#include <vector>

enum InteriorType { INT_NONE = 0, INT_SALOON, INT_STORE, INT_SHERIFF, INT_HOTEL, INT_BANK, INT_CABIN, INT_HOUSE, INT_BARN, INT_CHURCH };

enum FurnKind {
    F_TABLE, F_CHAIR, F_COUNTER, F_SHELF, F_BACKBAR, F_PIANO, F_STAIRS, F_DESK, F_CELL, F_SAFE,
    F_SOFA, F_STOVE, F_BARREL, F_CRATE, F_RUG, F_POSTER, F_BARS, F_LAMP, F_RACK, F_BENCH, F_KEYS,
    F_BED, F_DRESSER, F_PEW, F_ALTAR, F_PULPIT, F_CROSS, F_STALL, F_HAY, F_LOFTLADDER
};

// sx/sz: half extents in the item's own frame, h: height. Every item's front (the side you use it
// from, a counter's customer side, a shelf's open side) is its local -z. Chairs are the exception that
// proves it: the back is on -z, so whoever sits faces the item's yaw.
struct Furn { FurnKind k; float x, z, yaw, sx, sz, h; };
// job: 0 shopkeeper, 1 bartender, 2 patron, 3 clerk, 4 teller, 5 deputy, 6 resident, 7 preacher, 8 farmhand, 9 churchgoer
struct StaffPost { float x, z, yaw; bool sit; int job; };

struct InteriorLayout {
    std::vector<Furn> furn;
    std::vector<StaffPost> staff;
    Vec2 counter{0, 0};      // where the player stands to be served
    float counterYaw = 0;    // facing the server
    float ceil = 3.6f;       // ceiling height (above the foundation base)
};

constexpr float kWallT = 0.14f;     // wall thickness
constexpr float kDoorHalf = 0.7f;   // half width of the doorway
constexpr float kDoorH = 2.6f;      // doorway height above the base
constexpr float kFloorY = 0.34f;    // interior floor height above the base

// The shell of each building type: where the floor is, how thick the walls are, the doorway, the porch
// in front of it and the side windows (the indoor sunlight test in the shaders uses the same numbers).
struct InteriorShape {
    float floor = kFloorY, wallT = kWallT;   // floor above the foundation base; wall thickness inside the footprint
    float doorHalf = kDoorHalf, doorTop = kDoorH;
    float frontOuter = 0;                    // local z of the outside of the doorway (the street side)
    float ceil = 3.6f;
    float porchDepth = 0, porchY = 0, porchHalf = 0;
    int sideWin = 0; float winSpacing = 0, winHalf = 0.5f, winY0 = 1.25f, winY1 = 2.6f;
    float ambient = 0.16f;                   // share of the sky light that reaches the room
};
InteriorShape GetInteriorShape(int type, float w, float d, float h);
InteriorLayout GetInteriorLayout(int type, float w, float d, float h);
// Furniture that blocks movement (rugs, posters, lamps and chairs do not).
bool FurnSolid(FurnKind k);
