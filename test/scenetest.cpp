// Scenery test harness: generates the world, renders from a camera, saves a screenshot, exits.
// usage: scenetest.exe x y z yaw pitch timeOfDay seconds
#include "../src/Platform.h"
#include "../src/Renderer.h"
#include "../src/World.h"
#include <shellapi.h>
#include <array>
int WINAPI WinMain(HINSTANCE, HINSTANCE, LPSTR, int) {
    LogInit("scenetest.log");
    int argc; LPWSTR* wargv = CommandLineToArgvW(GetCommandLineW(), &argc);
    float a[7] = {-160, 0, -60, 0.3f, -0.05f, 17.6f, 6};
    for (int i = 1; i < argc && i <= 7; i++) a[i - 1] = (float)_wtof(wargv[i]);
    g_platform.Init("Sundown Ridge - scene test", 1280, 720);
    g_gfx.Init(g_platform.hwnd, g_platform.width, g_platform.height);
    g_renderer.Init();
    double t0 = g_platform.Now();
    g_world.BuildMeshes(g_renderer);
    g_world.Generate(1234, [](float p, const char* s) { LOG("gen %.0f%% %s", p * 100, s); });
    LOG("generation %.2f s", g_platform.Now() - t0);
    g_renderer.FinalizeMeshes();
    g_renderer.SetWorld(&g_world);
    Camera cam; Environment env;
    env.timeOfDay = a[5]; env.Recompute();
    cam.pos = Vec3(a[0], a[1], a[2]);
    if (a[1] <= 0) cam.pos.y = g_world.GroundHeight(a[0], a[2]) + 2.0f;
    cam.yaw = a[3]; cam.pitch = a[4];
    // optional shots.txt: lines of "x y z yaw pitch time"
    std::vector<std::array<float, 6>> shots;
    if (FILE* sf = fopen("shots.txt", "r")) {
        std::array<float, 6> s;
        while (fscanf(sf, "%f %f %f %f %f %f", &s[0], &s[1], &s[2], &s[3], &s[4], &s[5]) == 6) shots.push_back(s);
        fclose(sf);
    }
    size_t shotIdx = 0;
    double shotTimer = 0;
    auto applyShot = [&](const std::array<float, 6>& s) {
        cam.pos = Vec3(s[0], s[1], s[2]);
        if (s[1] <= 0) cam.pos.y = g_world.GroundHeight(s[0], s[2]) + (s[1] < 0 ? -s[1] : 2.0f);
        cam.yaw = s[3]; cam.pitch = s[4]; env.timeOfDay = s[5];
    };
    if (!shots.empty()) applyShot(shots[0]);
    double start = g_platform.Now(); int frames = 0; bool shot = false;
    while (!g_platform.quit) {
        if (!shots.empty()) {
            shotTimer += 1 / 60.0;
            if (shotTimer > 1.5) {
                g_renderer.RequestScreenshot();
                shotTimer = 0;
                shotIdx++;
                if (shotIdx > shots.size()) break;
            }
        }
        g_platform.Pump();
        if (g_platform.resized) { g_platform.resized = false; g_gfx.Resize(g_platform.width, g_platform.height); g_renderer.OnResize(); }
        env.Update(1 / 60.0f, 0, false);
        cam.fov = 62 * PI / 180;
        g_gfx.BeginFrame();
        g_renderer.BeginFrame(cam, env);
        g_world.DrawProps(g_renderer, cam, g_renderer.settings.treeDistance);
        double el = g_platform.Now() - start;
        if (!shot && el > a[6]) { g_renderer.RequestScreenshot(); shot = true; }
        g_renderer.Render();
        g_gfx.EndFrame(true);
        g_renderer.AfterPresent();
        if (!shots.empty() && shotTimer == 0 && shotIdx > 0 && shotIdx < shots.size()) applyShot(shots[shotIdx]);
        g_platform.EndFrame();
        frames++;
        if (shots.empty() && shot && el > a[6] + 0.5) break;
    }
    LOG("frames %d fps %.1f gpu %.2f ms inst %d draws %d patches %d", frames, frames / (g_platform.Now() - start), g_gfx.gpuMs,
        g_renderer.stats_instances, g_renderer.stats_draws, g_renderer.stats_patches);
    g_renderer.Shutdown(); g_gfx.Shutdown();
    return 0;
}
