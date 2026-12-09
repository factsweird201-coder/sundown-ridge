// Interior layouts (see Interiors.h).
#include "Interiors.h"

bool FurnSolid(FurnKind k) {
    switch (k) {
    case F_RUG: case F_POSTER: case F_LAMP: case F_CHAIR: case F_BARS: case F_KEYS: case F_RACK: return false;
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

InteriorLayout GetInteriorLayout(int type, float w, float d, float h) {
    InteriorLayout L;
    const float ix = w * 0.5f - kWallT, iz = d * 0.5f - kWallT;   // inner half extents
    switch (type) {
    case INT_SALOON: {
        L.ceil = 3.9f;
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
        L.ceil = std::min(h - 0.15f, 4.0f);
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
        L.ceil = std::min(h - 0.15f, 3.9f);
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
        L.ceil = std::min(h - 0.15f, 4.2f);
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
        L.ceil = 3.9f;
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
