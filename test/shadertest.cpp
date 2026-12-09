// Compiles every shader entry point with the system d3dcompiler and logs errors.
#include "../src/Common.h"
#include <d3dcompiler.h>
#include "../src/ShaderSources.inc"
int main() {
    HMODULE m = LoadLibraryA("d3dcompiler_47.dll");
    auto fn = (pD3DCompile)GetProcAddress(m, "D3DCompile");
    FILE* f = fopen("shadertest.log", "w");
    struct E { const char* src; const char* name; const char* entry; const char* target; } es[] = {
        {kShader_sky, "sky", "FullscreenVS", "vs_5_0"}, {kShader_sky, "sky", "SkyLutPS", "ps_5_0"}, {kShader_sky, "sky", "SkyPS", "ps_5_0"},
        {kShader_terrain, "terrain", "TerrainVS", "vs_5_0"}, {kShader_terrain, "terrain", "TerrainShadowVS", "vs_5_0"}, {kShader_terrain, "terrain", "TerrainPS", "ps_5_0"},
        {kShader_mesh, "mesh", "MeshVS", "vs_5_0"}, {kShader_mesh, "mesh", "MeshShadowVS", "vs_5_0"}, {kShader_mesh, "mesh", "MeshShadowPS", "ps_5_0"}, {kShader_mesh, "mesh", "MeshPS", "ps_5_0"},
        {kShader_grass, "grass", "GrassVS", "vs_5_0"}, {kShader_grass, "grass", "GrassPS", "ps_5_0"},
        {kShader_water, "water", "WaterVS", "vs_5_0"}, {kShader_water, "water", "WaterPS", "ps_5_0"},
        {kShader_particles, "particles", "ParticleVS", "vs_5_0"}, {kShader_particles, "particles", "ParticlePS", "ps_5_0"},
        {kShader_post, "post", "BloomDownPS", "ps_5_0"}, {kShader_post, "post", "BloomUpPS", "ps_5_0"}, {kShader_post, "post", "GodRaysPS", "ps_5_0"},
        {kShader_post, "post", "CompositePS", "ps_5_0"}, {kShader_post, "post", "FxaaPS", "ps_5_0"}, {kShader_post, "post", "CopyPS", "ps_5_0"},
        {kShader_ui, "ui", "UiVS", "vs_5_0"}, {kShader_ui, "ui", "UiPS", "ps_5_0"},
    };
    int fails = 0;
    for (auto& e : es) {
        std::string s = std::string(kShader_common) + "\n" + e.src;
        ID3DBlob *code = nullptr, *err = nullptr;
        double t0 = GetTickCount();
        HRESULT hr = fn(s.c_str(), s.size(), e.name, nullptr, nullptr, e.entry, e.target, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &err);
        fprintf(f, "%-10s %-16s %s %s (%.0f ms)\n", e.name, e.entry, SUCCEEDED(hr) ? "OK" : "FAIL", code ? std::to_string(code->GetBufferSize()).c_str() : "", GetTickCount() - t0);
        if (err) fprintf(f, "%.*s\n", (int)err->GetBufferSize(), (char*)err->GetBufferPointer());
        if (FAILED(hr)) fails++;
        fflush(f);
    }
    fprintf(f, "fails=%d\n", fails);
    return fails;
}
