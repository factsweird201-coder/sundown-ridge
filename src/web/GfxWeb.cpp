// WebGPU backend for the browser build. The renderer records into a D3D12-shaped
// command list (web/d3d_shim.h); this file owns resources and hands each frame's
// command stream, descriptor tables and upload memory to JavaScript (web/gfx.js).
#ifdef __EMSCRIPTEN__
#include "../Gfx.h"
#include <emscripten.h>

Gfx g_gfx;

extern "C" {
// implemented in web/gfx_lib.js
void sr_gfx_configure(u32 w, u32 h);
u32 sr_create_buffer(const void* data, u32 size);
u32 sr_create_texture(u32 w, u32 h, u32 d, u32 is3d, u32 fmt, u32 mips, u32 layers, const void* data, u32 bpp, u32 rowPitch);
u32 sr_create_target(u32 w, u32 h, u32 fmt);
void sr_destroy_texture(u32 id);
void sr_destroy_buffer(u32 id);
u32 sr_create_pipeline(const char* json);
void sr_submit(const u32* cmds, u32 ncmds, const u32* tables, u32 ntables, const Gfx::SrvDesc* srvs, u32 nsrvs, const u8* upload, u32 uploadUsed);
}

static const u64 kUploadBufferId = 1;   // the JS side reserves buffer id 1 for the per-frame upload ring

bool Gfx::Init(HWND, u32 w, u32 h) {
    width = w; height = h;
    backFormat = DXGI_FORMAT_R8G8B8A8_UNORM;
    adapterName = "WebGPU";
    uploadMem = (u8*)malloc(kUploadSize);
    srvs.resize(1);                       // slot 0 = null
    cl = &webList;
    sr_gfx_configure(w, h);
    return true;
}

void Gfx::Shutdown() {}
void Gfx::Resize(u32 w, u32 h) { width = w; height = h; sr_gfx_configure(w, h); }
void Gfx::WaitIdle() {}

void Gfx::BeginFrame() {
    webList.s.clear();
    tables.clear();
    uploadOffset = 0;
}

void Gfx::EndFrame(bool) {
    sr_submit(webList.s.data(), (u32)webList.s.size(), tables.data(), (u32)(tables.size() / kTableSize), srvs.data(), (u32)srvs.size(),
              uploadMem, (u32)uploadOffset);
    frameIndex = (frameIndex + 1) % kFramesInFlight;
    frameCount++;
}

void Gfx::Timestamp(const char*) {}

u32 Gfx::AllocSrvSlot() {
    if (!srvFree.empty()) { u32 s = srvFree.back(); srvFree.pop_back(); return s; }
    srvs.push_back({});
    return (u32)srvs.size() - 1;
}

D3D12_GPU_DESCRIPTOR_HANDLE Gfx::BindTable(const u32* slots, u32 count) {
    u32 base = (u32)tables.size();
    for (u32 i = 0; i < kTableSize; i++) {
        u32 s = i < count ? slots[i] : (i >= 8 ? tableTail[i - 8] : kInvalid);
        if (s == kInvalid || s >= srvs.size()) s = 0;
        tables.push_back(s);
    }
    return {(u64)(base / kTableSize)};
}

void Gfx::WriteUploadBufferSrv(u32 slot, const UploadAlloc& a, u32 numFloat4) {
    if (slot >= srvs.size()) return;
    srvs[slot] = {2, 0, (u32)((u8*)a.cpu - uploadMem), std::max(1u, numFloat4) * 16};
}

UploadAlloc Gfx::Upload(size_t size, size_t align) {
    size_t off = (uploadOffset + align - 1) & ~(align - 1);
    if (off + size > kUploadSize) Fatal("Per-frame upload buffer overflow (%zu bytes requested)", size);
    uploadOffset = off + size;
    return {uploadMem + off, (kUploadBufferId << 32) | (u64)off};
}

GpuBuffer Gfx::CreateStaticBuffer(const void* data, u32 size) {
    GpuBuffer b; b.size = size;
    b.id = sr_create_buffer(data, size);
    b.va = (u64)b.id << 32;
    return b;
}

static u32 NewSrv(Gfx& g, u32 texId) { u32 s = g.AllocSrvSlot(); g.srvs[s] = {1, texId, 0, 0}; return s; }

Texture Gfx::CreateTexture2D(u32 w, u32 h, DXGI_FORMAT fmt, const void* pixels, u32 rowPitch, u32 bpp, u32 mips, u32 layers) {
    Texture t; t.w = w; t.h = h; t.fmt = fmt;
    mips = std::max(1u, std::min(mips, 16u));
    layers = std::max(1u, layers);
    t.id = sr_create_texture(w, h, layers, 0, fmt, mips, layers, pixels, bpp, rowPitch);
    t.srv = NewSrv(*this, t.id);
    return t;
}

Texture Gfx::CreateTexture3D(u32 w, u32 h, u32 d, DXGI_FORMAT fmt, const void* pixels, u32 bpp) {
    Texture t; t.w = w; t.h = h; t.fmt = fmt;
    t.id = sr_create_texture(w, h, d, 1, fmt, 1, 1, pixels, bpp, w * bpp);
    t.srv = NewSrv(*this, t.id);
    return t;
}

Texture Gfx::CreateRenderTarget(u32 w, u32 h, DXGI_FORMAT fmt, const float clear[4]) {
    Texture t; t.w = w; t.h = h; t.fmt = fmt;
    memcpy(t.clear, clear, sizeof t.clear);
    t.id = sr_create_target(w, h, fmt);
    t.rtv = (u32)rtvTex.size(); rtvTex.push_back(t.id);
    t.srv = NewSrv(*this, t.id);
    return t;
}

Texture Gfx::CreateDepth(u32 w, u32 h, DXGI_FORMAT fmt, bool shaderVisible) {
    Texture t; t.w = w; t.h = h; t.fmt = fmt; t.clear[0] = 1.0f;
    t.id = sr_create_target(w, h, fmt);
    t.dsv = (u32)dsvTex.size(); dsvTex.push_back(t.id);
    if (shaderVisible) t.srv = NewSrv(*this, t.id);
    return t;
}

void Gfx::Destroy(Texture& t) {
    if (t.id) sr_destroy_texture(t.id);
    if (t.srv != kInvalid && t.srv != 0 && t.srv < srvs.size()) { srvs[t.srv] = {}; srvFree.push_back(t.srv); }
    if (t.rtv != kInvalid && t.rtv < rtvTex.size()) rtvTex[t.rtv] = 0;
    if (t.dsv != kInvalid && t.dsv < dsvTex.size()) dsvTex[t.dsv] = 0;
    t = Texture{};
}

void Gfx::Destroy(GpuBuffer& b) { if (b.id) sr_destroy_buffer(b.id); b = GpuBuffer{}; }
void Gfx::DeferRelease(IUnknown*) {}
void Gfx::Transition(Texture& t, D3D12_RESOURCE_STATES to) { t.state = to; }
void Gfx::TransitionBackBuffer(D3D12_RESOURCE_STATES) {}
void Gfx::FlushBarriers() {}

void Gfx::SetRenderTargets(Texture* const* rts, u32 count, Texture* depth) {
    D3D12_CPU_DESCRIPTOR_HANDLE h[4]; D3D12_CPU_DESCRIPTOR_HANDLE d{depth ? depth->id : 0u};
    for (u32 i = 0; i < count; i++) h[i] = {rts[i]->id};
    cl->OMSetRenderTargets(count, h, FALSE, depth ? &d : nullptr);
    u32 w = count ? rts[0]->w : depth->w, hh = count ? rts[0]->h : depth->h;
    SetViewport(w, hh);
}

void Gfx::SetBackBufferTarget() {
    D3D12_CPU_DESCRIPTOR_HANDLE h{0xFFFFFFFFu};
    cl->OMSetRenderTargets(1, &h, FALSE, nullptr);
    SetViewport(width, height);
}

void Gfx::SetViewport(u32 w, u32 h) {
    D3D12_VIEWPORT vp{0, 0, (float)w, (float)h, 0, 1};
    D3D12_RECT sr{0, 0, (LONG)w, (LONG)h};
    cl->RSSetViewports(1, &vp);
    cl->RSSetScissorRects(1, &sr);
}

ID3DBlob* Gfx::Compile(const char*, const char*, const char* entry, const char*, const D3D_SHADER_MACRO*) {
    ID3DBlob* b = new ID3DBlob;
    b->entry = entry;
    return b;
}

ID3D12PipelineState* Gfx::CreatePipeline(const PipelineDesc& d, ID3D12RootSignature*) {
    std::string j = "{\"vs\":\"" + d.vs->entry + "\",\"ps\":\"" + (d.ps ? d.ps->entry : std::string()) + "\",\"layout\":[";
    char buf[256];
    for (u32 i = 0; i < d.layoutCount; i++) {
        const auto& e = d.layout[i];
        snprintf(buf, sizeof buf, "%s{\"sem\":\"%s\",\"idx\":%u,\"fmt\":%u,\"slot\":%u,\"off\":%u,\"inst\":%d}", i ? "," : "", e.SemanticName,
                 e.SemanticIndex, (u32)e.Format, e.InputSlot, e.AlignedByteOffset, e.InputSlotClass == D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA ? 1 : 0);
        j += buf;
    }
    j += "],\"rt\":[";
    for (u32 i = 0; i < d.numRT; i++) { snprintf(buf, sizeof buf, "%s%u", i ? "," : "", (u32)d.rtFormats[i]); j += buf; }
    snprintf(buf, sizeof buf, "],\"ds\":%u,\"blend\":%d,\"cull\":%d,\"dt\":%d,\"dw\":%d,\"df\":%d,\"bias\":%d,\"slope\":%g}", (u32)d.dsFormat, (int)d.blend,
             (int)d.cull, d.depthTest ? 1 : 0, d.depthWrite ? 1 : 0, (int)d.depthFunc, d.depthBias, d.slopeBias);
    j += buf;
    ID3D12PipelineState* p = new ID3D12PipelineState;
    p->id = sr_create_pipeline(j.c_str());
    return p;
}
#endif
