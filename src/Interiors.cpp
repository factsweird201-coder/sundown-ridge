// Interior layouts (see Interiors.h).
#include "Interiors.h"

bool FurnSolid(FurnKind k) {
    switch (k) {
    case F_RUG: case F_POSTER: case F_LAMP: case F_CHAIR: case F_BARS: case F_KEYS: case F_RACK: case F_CROSS: case F_LOFTLADDER: return false;
    default: return true;
    }
}

namespace {
// a round table with chairs set around it (angles in radians, 0 = chair on the table's -z side)
void TableWithChairs(InteriorLayout& L, float x, float z, float r, std::initializer_list<float> angles) {
    L.furn.push_back({F_TABLE, x, z, 0, r, r, 0.76f});
    for (float a : angles) {
        float cx = x - sinf(a) * (r + 0.42f), cz = z - cosf(a) * (r + 0.42f);
        L.furn.push_back({F_CHAIR, cx, cz, a, 0.22f, 0.22f, 0.95f});
    }
}
}

InteriorShape GetInteriorShape(int type, float w, float d, float h) {
    InteriorShape S;
    switch (type) {
    case INT_CABIN:    // log cabin: logs centred on the wall line, door 1 m, windows in the front only
        S.floor = 0.33f; S.wallT = 0.16f; S.doorHalf = 0.5f; S.doorTop = 2.35f; S.frontOuter = -d * 0.5f - 0.16f;
        S.ceil = 2.9f; S.porchDepth = 1.9f; S.porchY = 0.3f; S.porchHalf = w * 0.5f;
        break;
    case INT_HOUSE:    // frame house: one window in each side wall
        S.floor = 0.48f; S.doorHalf = 0.5f; S.doorTop = 2.65f; S.frontOuter = -d * 0.5f;
        S.ceil = 3.1f; S.porchDepth = 2.0f; S.porchY = 0.45f; S.porchHalf = w * 0.5f;
        S.sideWin = 1; S.winHalf = 0.45f; S.winY0 = 1.2f; S.winY1 = 2.6f;
        break;
    case INT_BARN:     // big double doors standing open, a hay loft overhead
        S.floor = 0.43f; S.doorHalf = 2.3f; S.doorTop = 4.2f; S.frontOuter = -d * 0.5f;
        S.ambient = 0.42f;
        S.ceil = 4.6f; S.porchDepth = 1.4f; S.porchY = 0.22f; S.porchHalf = 2.5f;   // a plank ramp
        break;
    case INT_CHURCH:   // entered through the bell tower; three tall windows a side
        S.floor = 0.53f; S.doorHalf = 0.8f; S.doorTop = 3.3f; S.frontOuter = -d * 0.5f - 2.0f;
        S.ceil = 5.9f; S.porchDepth = 1.3f; S.porchY = 0.28f; S.porchHalf = 1.5f;   // the church step
        S.ambient = 0.22f;
        S.sideWin = 3; S.winSpacing = 5.0f; S.winHalf = 0.55f; S.winY0 = 2.0f; S.winY1 = 4.6f;
        break;
    default:           // the false-front buildings on Main Street
        S.frontOuter = -d * 0.5f - 0.2f;
        S.porchDepth = 2.8f; S.porchY = 0.35f; S.porchHalf = w * 0.5f + 0.3f;
        S.sideWin = 2; S.winSpacing = d * 0.5f;
        S.ceil = type == INT_SALOON || type == INT_HOTEL ? 3.9f : (type == INT_BANK ? std::min(h - 0.15f, 4.2f) : std::min(h - 0.15f, type == INT_SHERIFF ? 3.9f : 4.0f));
        break;
    }
    return S;
}

InteriorLayout GetInteriorLayout(int type, float w, float d, float h) {
    InteriorLayout L;
    const InteriorShape S = GetInteriorShape(type, w, d, h);
    const float ix = w * 0.5f - S.wallT, iz = d * 0.5f - S.wallT;   // inner half extents
    L.ceil = S.ceil;
    switch (type) {
    case INT_CABIN: {   // one room: bed, stove, table, shelf
        L.furn.push_back({F_BED, -ix + 0.52f, iz - 1.02f, 0, 0.48f, 0.98f, 0.95f});
        L.furn.push_back({F_STOVE, ix - 0.42f, 0.2f, PI / 2, 0.3f, 0.3f, L.ceil});
        TableWithChairs(L, 0.55f, 0.95f, 0.42f, {PI * 0.5f, PI * 1.5f});
        L.furn.push_back({F_SHELF, -ix + 0.22f, -iz + 1.05f, -PI / 2, 0.6f, 0.2f, 1.7f});
        L.furn.push_back({F_BARREL, ix - 0.45f, -iz + 0.5f, 0, 0.28f, 0.28f, 0.85f});
        L.furn.push_back({F_RUG, -0.1f, -0.4f, 0, 0.9f, 0.7f, 0.01f});
        L.furn.push_back({F_LAMP, 0.2f, 0.1f, 0, 0.15f, 0.15f, L.ceil});
        L.staff.push_back({0.55f + 0.84f, 0.95f, PI * 1.5f, true, 6});
        break;
    }
    case INT_HOUSE: {   // parlour and bedroom in one: sofa, table, bed, dresser, bookcase, stove
        L.furn.push_back({F_BED, ix - 0.55f, iz - 1.02f, 0, 0.5f, 0.98f, 0.95f});
        L.furn.push_back({F_DRESSER, ix - 0.27f, -1.5f, PI / 2, 0.55f, 0.25f, 1.0f});
        L.furn.push_back({F_STOVE, -ix + 0.5f, iz - 0.5f, 0, 0.3f, 0.3f, L.ceil});
        L.furn.push_back({F_SHELF, -0.6f, iz - 0.24f, 0, 0.75f, 0.22f, 2.0f});
        TableWithChairs(L, -1.5f, 0.6f, 0.48f, {0.0f, PI * 0.5f, PI});
        L.furn.push_back({F_SOFA, -ix + 0.45f, -1.6f, -PI / 2, 0.9f, 0.42f, 0.85f});
        L.furn.push_back({F_RUG, 0.0f, -1.0f, 0, 1.3f, 0.95f, 0.01f});
        L.furn.push_back({F_LAMP, -1.2f, 0.4f, 0, 0.15f, 0.15f, L.ceil});
        L.furn.push_back({F_LAMP, 1.6f, -0.8f, 0, 0.15f, 0.15f, L.ceil});
        L.furn.push_back({F_POSTER, ix - 0.02f, 1.0f, PI / 2, 0.3f, 0.02f, 1.9f});
        L.staff.push_back({-1.5f, 0.6f - 0.9f, 0.0f, true, 6});
        break;
    }
    case INT_BARN: {    // stalls down both sides, hay at the back, a ladder to the loft
        for (int s = -1; s <= 1; s += 2)
            for (int k = 0; k < 3; k++)
                L.furn.push_back({F_STALL, s * (ix - 1.35f), -2.6f + k * 3.1f, s > 0 ? PI / 2 : -PI / 2, 1.5f, 1.35f, 1.45f});
        L.furn.push_back({F_HAY, -1.4f, iz - 0.7f, 0, 1.2f, 0.6f, 1.6f});
        L.furn.push_back({F_HAY, 1.2f, iz - 0.65f, 0.1f, 0.9f, 0.55f, 1.1f});
        L.furn.push_back({F_HAY, 0.2f, iz - 1.9f, -0.2f, 0.55f, 0.4f, 0.45f});
        L.furn.push_back({F_BARREL, ix - 0.5f, -iz + 0.9f, 0, 0.3f, 0.3f, 0.9f});
        L.furn.push_back({F_BARREL, ix - 1.15f, -iz + 0.7f, 0, 0.3f, 0.3f, 0.9f});
        L.furn.push_back({F_CRATE, -ix + 0.6f, -iz + 0.8f, 0.2f, 0.45f, 0.45f, 0.9f});
        L.furn.push_back({F_LOFTLADDER, 2.6f, iz - 0.3f, 0, 0.3f, 0.12f, L.ceil});
        L.furn.push_back({F_LAMP, 0.0f, -2.0f, 0, 0.15f, 0.15f, L.ceil});
        L.furn.push_back({F_LAMP, 0.0f, 3.5f, 0, 0.15f, 0.15f, L.ceil});
        L.staff.push_back({-0.6f, iz - 2.4f, PI, false, 8});
        break;
    }
    case INT_CHURCH: {  // pews either side of the aisle, the altar and pulpit at the far end
        for (int r = 0; r < 7; r++)
            for (int s = -1; s <= 1; s += 2)
                L.furn.push_back({F_PEW, s * 2.45f, -6.2f + r * 1.45f, 0, 1.85f, 0.3f, 0.95f});
        L.furn.push_back({F_ALTAR, 0.0f, iz - 1.6f, 0, 1.1f, 0.45f, 1.0f});
        L.furn.push_back({F_PULPIT, 2.7f, iz - 3.1f, PI * 0.15f, 0.4f, 0.35f, 1.25f});
        L.furn.push_back({F_CROSS, 0.0f, iz - 0.02f, 0, 0.6f, 0.02f, 4.4f});
        L.furn.push_back({F_RUG, 0.0f, -1.6f, 0, 0.55f, 6.8f, 0.01f});
        for (int k = 0; k < 4; k++) L.furn.push_back({F_LAMP, k < 2 ? -1.6f : 1.6f, (k & 1) ? 3.0f : -3.5f, 0, 0.15f, 0.15f, L.ceil});
        L.staff.push_back({0.5f, iz - 2.6f, PI, false, 7});
        L.staff.push_back({-2.6f, -6.2f + 2 * 1.45f + 0.04f, 0.0f, true, 9});   // pews face the altar (+z)
        L.staff.push_back({2.2f, -6.2f + 4 * 1.45f + 0.04f, 0.0f, true, 9});
        break;
    }
    case INT_SALOON: {
        L.furn.push_back({F_COUNTER, ix - 2.7f, 0.6f, PI / 2, 4.3f, 0.38f, 1.1f});
        L.furn.push_back({F_BACKBAR, ix - 0.36f, 0.6f, PI / 2, 4.0f, 0.34f, 2.7f});
        L.furn.push_back({F_STAIRS, -ix + 0.62f, iz - 3.3f, 0, 0.6f, 3.2f, L.ceil});
        L.furn.push_back({F_PIANO, -ix + 0.38f, -2.6f, -PI / 2, 0.8f, 0.32f, 1.3f});
        TableWithChairs(L, -2.2f, -4.4f, 0.52f, {0.0f, 2.1f, 4.2f});
        TableWithChairs(L, -2.6f, -0.6f, 0.52f, {0.6f, 2.7f, 4.8f});
        TableWithChairs(L, -0.2f, 2.6f, 0.52f, {0.3f, 2.4f, 4.5f});
        TableWithChairs(L, -2.9f, 3.6f, 0.48f, {1.6f, 3.7f});
        L.furn.push_back({F_POSTER, -ix + 0.02f, 0.9f, -PI / 2, 0.45f, 0.02f, 2.0f});
        L.furn.push_back({F_POSTER, -ix + 0.02f, -5.6f, -PI / 2, 0.5f, 0.02f, 2.1f});
        L.furn.push_back({F_STOVE, -ix + 0.5f, -6.9f, 0, 0.3f, 0.3f, L.ceil});
        L.furn.push_back({F_LAMP, -1.4f, -3.0f, 0, 0.15f, 0.15f, L.ceil});
        L.furn.push_back({F_LAMP, -1.2f, 2.6f, 0, 0.15f, 0.15f, L.ceil});
        L.furn.push_back({F_LAMP, ix - 2.3f, 0.6f, 0, 0.15f, 0.15f, L.ceil});
        L.staff.push_back({ix - 1.55f, 0.4f, -PI / 2, false, 1});
        L.staff.push_back({-2.2f - 0.0f, -4.4f - 0.94f, 0.0f, true, 2});
        L.staff.push_back({-2.6f - sinf(2.7f) * 0.94f, -0.6f - cosf(2.7f) * 0.94f, 2.7f, true, 2});
        L.staff.push_back({-0.2f - sinf(4.5f) * 0.94f, 2.6f - cosf(4.5f) * 0.94f, 4.5f, true, 2});
        L.counter = Vec2(ix - 3.45f, 0.4f); L.counterYaw = PI / 2;
        break;
    }
    case INT_STORE: {
        L.furn.push_back({F_COUNTER, ix - 2.1f, 1.2f, PI / 2, 2.4f, 0.36f, 1.0f});
        L.furn.push_back({F_SHELF, ix - 0.32f, 1.4f, PI / 2, 3.4f, 0.3f, 2.6f});
        L.furn.push_back({F_SHELF, -ix + 0.32f, 0.6f, -PI / 2, 4.4f, 0.3f, 2.5f});
        L.furn.push_back({F_SHELF, -1.2f, iz - 0.32f, 0, 2.3f, 0.3f, 2.4f});
        L.furn.push_back({F_BARREL, -ix + 1.05f, -iz + 0.9f, 0, 0.3f, 0.3f, 0.9f});
        L.furn.push_back({F_BARREL, -ix + 1.75f, -iz + 1.05f, 0, 0.3f, 0.3f, 0.9f});
        L.furn.push_back({F_CRATE, -1.0f, -1.6f, 0.3f, 0.4f, 0.4f, 0.8f});
        L.furn.push_back({F_CRATE, -1.1f, -0.7f, -0.2f, 0.35f, 0.35f, 0.7f});
        L.furn.push_back({F_STOVE, 0.6f, iz - 1.4f, 0, 0.32f, 0.32f, L.ceil});
        L.furn.push_back({F_RUG, -0.2f, -1.2f, 0, 1.1f, 1.8f, 0.01f});
        L.furn.push_back({F_LAMP, -0.6f, -1.8f, 0, 0.15f, 0.15f, L.ceil});
        L.furn.push_back({F_LAMP, 0.4f, 2.4f, 0, 0.15f, 0.15f, L.ceil});
        L.staff.push_back({ix - 1.2f, 1.2f, -PI / 2, false, 0});
        L.counter = Vec2(ix - 2.9f, 1.2f); L.counterYaw = PI / 2;
        break;
    }
    case INT_SHERIFF: {
        float cellZ = iz - 2.3f;
        L.furn.push_back({F_CELL, -ix * 0.5f, (cellZ + iz) * 0.5f, 0, ix * 0.5f, (iz - cellZ) * 0.5f, 2.5f});
        L.furn.push_back({F_CELL, ix * 0.5f, (cellZ + iz) * 0.5f, 0, ix * 0.5f, (iz - cellZ) * 0.5f, 2.5f});
        L.furn.push_back({F_DESK, -1.4f, -0.9f, 0, 0.8f, 0.42f, 0.78f});
        L.furn.push_back({F_CHAIR, -1.4f, -0.05f, PI, 0.22f, 0.22f, 0.95f});
        L.furn.push_back({F_CHAIR, -1.2f, -2.0f, 0.2f, 0.22f, 0.22f, 0.95f});
        L.furn.push_back({F_RACK, -ix + 0.04f, 0.6f, -PI / 2, 0.7f, 0.05f, 2.0f});
        L.furn.push_back({F_POSTER, ix - 0.02f, -1.6f, PI / 2, 0.32f, 0.02f, 1.9f});
        L.furn.push_back({F_POSTER, ix - 0.02f, -0.7f, PI / 2, 0.32f, 0.02f, 1.9f});
        L.furn.push_back({F_POSTER, ix - 0.02f, 0.2f, PI / 2, 0.32f, 0.02f, 1.9f});
        L.furn.push_back({F_STOVE, ix - 0.6f, -iz + 0.9f, 0, 0.3f, 0.3f, L.ceil});
        L.furn.push_back({F_BENCH, ix - 0.35f, -iz + 2.6f, PI / 2, 0.8f, 0.2f, 0.45f});
        L.furn.push_back({F_LAMP, -0.6f, -1.0f, 0, 0.15f, 0.15f, L.ceil});
        L.furn.push_back({F_LAMP, 0.0f, cellZ + 1.1f, 0, 0.15f, 0.15f, L.ceil});
        L.staff.push_back({-1.4f, -0.05f, PI, true, 5});
        L.counter = Vec2(-1.4f, -1.75f); L.counterYaw = 0;
        break;
    }
    case INT_BANK: {
        float cz = 0.9f;
        L.furn.push_back({F_COUNTER, -0.55f, cz, 0, ix - 0.55f, 0.38f, 1.1f});
        L.furn.push_back({F_BARS, -0.55f, cz, 0, ix - 0.55f, 0.05f, 2.3f});
        L.furn.push_back({F_SAFE, -ix + 0.75f, iz - 0.7f, 0, 0.6f, 0.55f, 1.7f});
        L.furn.push_back({F_DESK, ix - 1.4f, iz - 1.5f, 0, 0.75f, 0.4f, 0.78f});
        L.furn.push_back({F_CHAIR, ix - 1.4f, iz - 2.3f, 0, 0.22f, 0.22f, 0.95f});
        L.furn.push_back({F_BENCH, -ix + 0.35f, -iz + 2.2f, -PI / 2, 0.9f, 0.2f, 0.45f});
        L.furn.push_back({F_POSTER, ix - 0.02f, -iz + 2.0f, PI / 2, 0.4f, 0.02f, 1.9f});
        L.furn.push_back({F_RUG, 0.0f, -iz + 2.0f, 0, 1.0f, 1.5f, 0.01f});
        L.furn.push_back({F_LAMP, -0.5f, -1.6f, 0, 0.15f, 0.15f, L.ceil});
        L.furn.push_back({F_LAMP, 0.5f, iz - 2.0f, 0, 0.15f, 0.15f, L.ceil});
        L.staff.push_back({0.6f, cz + 0.85f, PI, false, 4});
        L.counter = Vec2(0.6f, cz - 0.9f); L.counterYaw = 0;
        break;
    }
    case INT_HOTEL: {
        L.furn.push_back({F_COUNTER, ix - 2.2f, 1.8f, 0, 1.6f, 0.4f, 1.05f});
        L.furn.push_back({F_KEYS, ix - 2.2f, iz - 0.02f, 0, 0.7f, 0.03f, 1.8f});
        L.furn.push_back({F_STAIRS, -ix + 0.62f, iz - 3.4f, 0, 0.6f, 3.3f, L.ceil});
        L.furn.push_back({F_SOFA, -1.9f, -iz + 1.0f, PI, 1.0f, 0.42f, 0.85f});
        L.furn.push_back({F_CHAIR, 0.3f, -iz + 2.6f, -PI * 0.6f, 0.26f, 0.26f, 1.0f});
        L.furn.push_back({F_TABLE, -1.9f, -iz + 2.4f, 0, 0.4f, 0.4f, 0.5f});
        L.furn.push_back({F_RUG, -1.2f, -iz + 2.3f, 0, 1.6f, 1.4f, 0.01f});
        L.furn.push_back({F_STOVE, ix - 0.6f, -iz + 1.0f, 0, 0.3f, 0.3f, L.ceil});
        L.furn.push_back({F_POSTER, -ix + 0.02f, -1.6f, -PI / 2, 0.45f, 0.02f, 2.0f});
        L.furn.push_back({F_LAMP, -1.0f, -iz + 2.4f, 0, 0.15f, 0.15f, L.ceil});
        L.furn.push_back({F_LAMP, ix - 2.2f, 1.2f, 0, 0.15f, 0.15f, L.ceil});
        L.staff.push_back({ix - 2.2f, 2.75f, PI, false, 3});
        L.staff.push_back({-1.9f, -iz + 0.95f, 0.0f, true, 2});
        L.counter = Vec2(ix - 2.2f, 0.85f); L.counterYaw = 0;
        break;
    }
    default: break;
    }
    return L;
}
