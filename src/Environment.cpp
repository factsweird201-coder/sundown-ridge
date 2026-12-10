// Time of day, sun/moon, atmosphere-derived lighting colours, weather.
#include "Renderer.h"

namespace {
const double kRe = 6360e3, kRa = 6420e3, kHr = 7994, kHm = 1200;
const Vec3 kBetaR(5.8e-6f, 13.5e-6f, 33.1e-6f);
const double kBetaM = 21e-6;

bool RaySphere(const Vec3& ro, const Vec3& rd, double r, double& t0, double& t1) {
    double b = Dot(ro, rd), c = Dot(ro, ro) - r * r, d = b * b - c;
    if (d < 0) return false;
    d = sqrt(d); t0 = -b - d; t1 = -b + d;
    return true;
}

// Optical depth (Rayleigh, Mie) from p along dir to the top of the atmosphere.
bool OpticalDepth(Vec3 p, Vec3 dir, double& odR, double& odM) {
    double t0, t1;
    RaySphere(p, dir, kRa, t0, t1);
    const int N = 16;
    double ds = t1 / N; odR = odM = 0;
    for (int i = 0; i < N; i++) {
        Vec3 q = p + dir * (float)(ds * (i + 0.5));
        double h = Length(q) - kRe;
        if (h < 0) return false;
        odR += exp(-h / kHr) * ds; odM += exp(-h / kHm) * ds;
    }
    return true;
}

Vec3 Transmittance(const Vec3& dir) {
    Vec3 p(0, (float)(kRe + 300), 0);
    double odR, odM;
    if (!OpticalDepth(p, dir, odR, odM)) return Vec3(0);
    return Vec3((float)exp(-(kBetaR.x * odR + kBetaM * 1.1 * odM)), (float)exp(-(kBetaR.y * odR + kBetaM * 1.1 * odM)),
                (float)exp(-(kBetaR.z * odR + kBetaM * 1.1 * odM)));
}

Vec3 Scatter(const Vec3& rd, const Vec3& L, float sunI) {
    Vec3 ro(0, (float)(kRe + 300), 0);
    double t0, t1;
    RaySphere(ro, rd, kRa, t0, t1);
    double tMax = t1, g0, g1;
    if (RaySphere(ro, rd, kRe, g0, g1) && g0 > 0) tMax = g0;
    const int N = 10;
    double ds = tMax / N, odR = 0, odM = 0;
    Vec3 sumR(0), sumM(0);
    for (int i = 0; i < N; i++) {
        Vec3 p = ro + rd * (float)(ds * (i + 0.5));
        double h = Length(p) - kRe;
        double hr = exp(-h / kHr) * ds, hm = exp(-h / kHm) * ds;
        odR += hr; odM += hm;
        double lR, lM;
        if (OpticalDepth(p, L, lR, lM)) {
            Vec3 tau = kBetaR * (float)(odR + lR) + Vec3((float)(kBetaM * 1.1 * (odM + lM)));
            Vec3 att(expf(-tau.x), expf(-tau.y), expf(-tau.z));
            sumR += att * (float)hr; sumM += att * (float)hm;
        }
    }
    float mu = Dot(rd, L);
    float phR = 3.0f / (16.0f * PI) * (1 + mu * mu);
    const float g = 0.76f;
    float phM = 3.0f / (8.0f * PI) * ((1 - g * g) * (1 + mu * mu)) / ((2 + g * g) * powf(std::max(1 + g * g - 2 * g * mu, 1e-4f), 1.5f));
    return (sumR * kBetaR * phR + sumM * (float)kBetaM * phM) * sunI;
}
}  // namespace

void Environment::Recompute() {
    // Sun path: rises in the east (+X) at 6:00, sets in the west at 18:00,
    // culminating towards the south (-Z) at ~55 degrees.
    float h = (timeOfDay - 12.0f) / 24.0f * TAU;
    const float tilt = 0.62f;
    sunDir = Normalize(Vec3(-sinf(h), cosf(h) * cosf(tilt) + 0.02f, -cosf(h) * sinf(tilt) * 0.9f));
    // Moon: roughly opposite, offset so it is not exactly antipodal.
    float mh = h + PI + 0.35f;
    moonDir = Normalize(Vec3(-sinf(mh), cosf(mh) * cosf(tilt + 0.15f), -cosf(mh) * sinf(tilt) * 0.6f));

    float elev = sunDir.y;
    night = Saturate((-elev + 0.02f) / 0.16f);
    sunIntensity = 20.0f;
    Vec3 T = Transmittance(sunDir.y > -0.02f ? Normalize(Vec3(sunDir.x, std::max(sunDir.y, 0.005f), sunDir.z)) : Vec3(0, 1, 0));
    float horizonFade = Saturate((elev + 0.03f) / 0.06f);
    float cloudDim = std::max(0.04f, 1.0f - cloudCover * 0.55f - rain * 0.3f - snow * 0.4f);   // a blizzard all but hides the sun
    sunColor = T * (5.2f * horizonFade * cloudDim);

    // Sky irradiance: average of a few sky directions.
    Vec3 dirs[7] = {Vec3(0, 1, 0), Normalize(Vec3(1, 0.6f, 0)), Normalize(Vec3(-1, 0.6f, 0)), Normalize(Vec3(0, 0.6f, 1)),
                    Normalize(Vec3(0, 0.6f, -1)), Normalize(Vec3(sunDir.x, 0.25f, sunDir.z)), Normalize(Vec3(-sunDir.x, 0.25f, -sunDir.z))};
    Vec3 sky(0);
    Vec3 Ls = sunDir.y > -0.2f ? sunDir : Vec3(sunDir.x, -0.2f, sunDir.z);
    for (auto& d : dirs) sky += Scatter(d, Normalize(Ls), sunIntensity);
    sky = sky / 7.0f;
    moonIntensity = Saturate(moonDir.y * 4.0f) * night * 0.12f;
    Vec3 nightAmb = Vec3(0.007f, 0.012f, 0.021f) + Vec3(0.028f, 0.042f, 0.062f) * (moonIntensity * 4);   // cool steel blue, not violet
    // overcast sky is greyer and flatter
    float grey = (sky.x + sky.y + sky.z) / 3.0f;
    sky = Lerp(sky, Vec3(grey) * 1.1f, Saturate(cloudCover * 0.5f + rain * 0.3f + snow * 0.4f));
    skyAmbient = sky * 1.05f + nightAmb;
    // ground bounce: warm, proportional to sun on the ground
    groundAmbient = Vec3(0.30f, 0.24f, 0.16f) * (Length(sunColor) * 0.06f * Saturate(elev * 3) + 0.0f) + skyAmbient * 0.35f;

    // Exposure: aim for a pleasant mid grey given the scene illuminance.
    float lum = 0.2126f * (sunColor.x * 0.35f + skyAmbient.x) + 0.7152f * (sunColor.y * 0.35f + skyAmbient.y) +
                0.0722f * (sunColor.z * 0.35f + skyAmbient.z);
    float target = 0.37f / std::max(lum, 0.0001f);
    exposure = Clamp(powf(target, 0.82f), 0.25f, Lerp(28.0f, 3.1f, Saturate(night)));   // nights stay dark so lamplight carries the scene
}

void Environment::Update(float dt, float timeScale, bool weatherChanges) {
    timeOfDay += dt * timeScale / 3600.0f;
    if (timeOfDay >= 24) { timeOfDay -= 24; day++; }
    if (timeOfDay < 0) timeOfDay += 24;
    windPhase += dt * (0.6f + wind * 1.4f);
    cloudScroll += dt * (6.0f + wind * 14.0f);
    gust = 0.5f + 0.5f * sinf(windPhase * 0.23f) * sinf(windPhase * 0.071f + 1.3f);
    if (weatherChanges) {
        static float timer = 0;
        timer -= dt * timeScale / 60.0f;
        if (timer <= 0) {
            timer = g_rng.Range(20, 60);   // game minutes until the next weather change
            float r = g_rng.F();
            if (r < 0.45f) { cloudTarget = g_rng.Range(0.1f, 0.35f); rainTarget = 0; }
            else if (r < 0.8f) { cloudTarget = g_rng.Range(0.35f, 0.6f); rainTarget = 0; }
            else if (r < 0.93f) { cloudTarget = g_rng.Range(0.6f, 0.85f); rainTarget = 0; }
            else { cloudTarget = g_rng.Range(0.8f, 0.95f); rainTarget = g_rng.Range(0.4f, 1.0f); }
        }
        cloudCover = Approach(cloudCover, cloudTarget, 0.002f * timeScale, dt);
        rain = Approach(rain, rainTarget, 0.003f * timeScale, dt);
        float rad = windPhase * 0.002f;
        windDir = Normalize(Vec2(cosf(rad + 0.6f), sinf(rad + 0.6f)));
    }
    Recompute();
}

const char* Environment::ClockString() const {
    static char buf[32];
    int hh = (int)timeOfDay, mm = (int)((timeOfDay - hh) * 60);
    snprintf(buf, sizeof buf, "%d:%02d %s", hh % 12 == 0 ? 12 : hh % 12, mm, hh < 12 ? "AM" : "PM");
    return buf;
}
