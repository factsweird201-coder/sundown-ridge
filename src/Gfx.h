// Direct3D 12 device layer: device/queue/swapchain, frames in flight, descriptor
// heaps, per-frame upload ring, resource creation and shader compilation.
#pragma once
#include "Common.h"
#ifdef __EMSCRIPTEN__
#include "web/d3d_shim.h"
#else
#include <d3d12.h>
#include <dxgi1_6.h>
#include <d3dcompiler.h>
#endif

constexpr u32 kFramesInFlight = 2;
constexpr u32 kBackBuffers = 3;
constexpr u32 kInvalid = 0xFFFFFFFFu;

struct GpuBuffer {
    ID3D12Resource* res = nullptr;
    u32 id = 0;           // web backend: JS buffer handle
    D3D12_GPU_VIRTUAL_ADDRESS va = 0;
    u32 size = 0;
};

struct Texture {
    ID3D12Resource* res = nullptr;
    u32 id = 0;           // web backend: JS texture handle
    u32 w = 0, h = 0;
    DXGI_FORMAT fmt = DXGI_FORMAT_UNKNOWN;
    D3D12_RESOURCE_STATES state = D3D12_RESOURCE_STATE_COMMON;
    u32 srv = kInvalid;   // index into the CPU staging SRV heap
    u32 rtv = kInvalid, dsv = kInvalid;
    float clear[4] = {0, 0, 0, 0};
};

struct UploadAlloc {
    void* cpu = nullptr;
    D3D12_GPU_VIRTUAL_ADDRESS gpu = 0;
};

struct PipelineDesc {
    ID3DBlob* vs = nullptr;
    ID3DBlob* ps = nullptr;
    const D3D12_INPUT_ELEMENT_DESC* layout = nullptr;
    u32 layoutCount = 0;
    DXGI_FORMAT rtFormats[4] = {DXGI_FORMAT_UNKNOWN};
    u32 numRT = 1;
    DXGI_FORMAT dsFormat = DXGI_FORMAT_UNKNOWN;
    enum Blend { Opaque, Alpha, Additive, Premultiplied } blend = Opaque;
    D3D12_CULL_MODE cull = D3D12_CULL_MODE_BACK;
    bool depthTest = true, depthWrite = true;
    D3D12_COMPARISON_FUNC depthFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;
    int depthBias = 0;
    float slopeBias = 0;
    bool wireframe = false;
};

class Gfx {
public:
    bool Init(HWND hwnd, u32 w, u32 h);
    void Shutdown();
    void Resize(u32 w, u32 h);
    void BeginFrame();
    void EndFrame(bool vsync);
    void WaitIdle();

    // --- descriptors
    // Persistent SRVs live in a CPU-only heap; each draw copies what it needs
    // into a contiguous block of the per-frame shader-visible ring.
    u32 AllocSrvSlot();
#ifdef __EMSCRIPTEN__
    D3D12_CPU_DESCRIPTOR_HANDLE RtvCpu(u32 i) const { return {i < rtvTex.size() ? rtvTex[i] : 0}; }
    D3D12_CPU_DESCRIPTOR_HANDLE DsvCpu(u32 i) const { return {i < dsvTex.size() ? dsvTex[i] : 0}; }
#else
    D3D12_CPU_DESCRIPTOR_HANDLE SrvCpu(u32 i) const { return {srvCpuStart.ptr + (SIZE_T)i * srvInc}; }
    D3D12_CPU_DESCRIPTOR_HANDLE RtvCpu(u32 i) const { return {rtvStart.ptr + (SIZE_T)i * rtvInc}; }
    D3D12_CPU_DESCRIPTOR_HANDLE DsvCpu(u32 i) const { return {dsvStart.ptr + (SIZE_T)i * dsvInc}; }
#endif
    // Copies `count` SRV slots (kInvalid = null texture) into the frame ring, returns the table start.
    // Every table is kTableSize SRVs (t1..t15). Entries past `count` come from tableTail (t9..t15).
    static constexpr u32 kTableSize = 15;
    u32 tableTail[7] = {kInvalid, kInvalid, kInvalid, kInvalid, kInvalid, kInvalid, kInvalid};
    // typed float4 buffer view of a per-frame upload allocation (valid for this frame only)
    void WriteUploadBufferSrv(u32 slot, const UploadAlloc& a, u32 numFloat4);
    D3D12_GPU_DESCRIPTOR_HANDLE BindTable(const u32* srvSlots, u32 count);

    // --- per-frame transient memory (upload heap)
    UploadAlloc Upload(size_t size, size_t align = 256);
    template <class T> D3D12_GPU_VIRTUAL_ADDRESS UploadCB(const T& data) {
        UploadAlloc a = Upload(sizeof(T), 256); memcpy(a.cpu, &data, sizeof(T)); return a.gpu;
    }

    // --- resources
    GpuBuffer CreateStaticBuffer(const void* data, u32 size);
    // mips > 1: `pixels` holds every level back to back, each tightly packed (rowPitch is for level 0).
    Texture CreateTexture2D(u32 w, u32 h, DXGI_FORMAT fmt, const void* pixels, u32 rowPitch, u32 bytesPerPixel, u32 mips = 1, u32 layers = 1);
    Texture CreateTexture3D(u32 w, u32 h, u32 d, DXGI_FORMAT fmt, const void* pixels, u32 bytesPerPixel);
    Texture CreateRenderTarget(u32 w, u32 h, DXGI_FORMAT fmt, const float clear[4]);
    Texture CreateDepth(u32 w, u32 h, DXGI_FORMAT fmt, bool shaderVisible);
    void Destroy(Texture& t);
    void Destroy(GpuBuffer& b);
    void DeferRelease(IUnknown* obj);   // release once the GPU is done with the current frame
    void Transition(Texture& t, D3D12_RESOURCE_STATES to);
    void TransitionBackBuffer(D3D12_RESOURCE_STATES to);
    void FlushBarriers();

    // --- helpers
    void SetRenderTargets(Texture* const* rts, u32 count, Texture* depth);
    void SetBackBufferTarget();
    void SetViewport(u32 w, u32 h);
#ifdef __EMSCRIPTEN__
    ID3D12Resource* BackBufferResource() const { return nullptr; }
    D3D12_CPU_DESCRIPTOR_HANDLE BackRtv() const { return {0xFFFFFFFFu}; }
#else
    ID3D12Resource* BackBufferResource() const { return backBuffers[backIndex]; }
    D3D12_CPU_DESCRIPTOR_HANDLE BackRtv() const { return RtvCpu(backRtv[backIndex]); }
#endif
    ID3DBlob* Compile(const char* src, const char* name, const char* entry, const char* target, const D3D_SHADER_MACRO* defines = nullptr);
    ID3D12PipelineState* CreatePipeline(const PipelineDesc& d, ID3D12RootSignature* rs);

#ifdef __EMSCRIPTEN__
    ID3D12GraphicsCommandList* cl = nullptr;
#else
    ID3D12Device* dev = nullptr;
    ID3D12CommandQueue* queue = nullptr;
    ID3D12GraphicsCommandList* cl = nullptr;
    IDXGIFactory4* factory = nullptr;
    IDXGISwapChain3* swap = nullptr;
#endif
    std::string adapterName;
    u64 adapterVram = 0;
    u32 width = 0, height = 0;
    u32 backIndex = 0, frameIndex = 0;
    u64 frameCount = 0;
    DXGI_FORMAT backFormat = DXGI_FORMAT_R8G8B8A8_UNORM;
    bool tearingSupported = false;
    float gpuMs = 0;
    // per-pass GPU profiling: Timestamp(name) marks the end of a pass
    static constexpr u32 kTs = 24;
    void Timestamp(const char* name);
    u32 passCount = 0;
    const char* passName[kTs] = {};
    float passMs[kTs] = {};

#ifdef __EMSCRIPTEN__
public:
    // web backend state (GfxWeb.cpp)
    struct SrvDesc { u32 kind = 0, id = 0, off = 0, size = 0; };   // kind 0 none, 1 texture, 2 upload-buffer view
    std::vector<SrvDesc> srvs;
    std::vector<u32> tables;            // kTableSize slots per bound table, this frame
    std::vector<u32> rtvTex, dsvTex;    // RTV/DSV index -> texture id
    u8* uploadMem = nullptr;
    size_t uploadOffset = 0;
    std::vector<u32> srvFree;
    static constexpr size_t kUploadSize = 24 << 20;
    WebCommandList webList;
#else
private:
    void CreateBackBuffers();
    void ImmediateBegin();
    void ImmediateEnd();
    u32 AllocRtv() { return rtvFree.empty() ? rtvCount++ : Pop(rtvFree); }
    u32 AllocDsv() { return dsvFree.empty() ? dsvCount++ : Pop(dsvFree); }
    static u32 Pop(std::vector<u32>& v) { u32 r = v.back(); v.pop_back(); return r; }

    struct Frame {
        ID3D12CommandAllocator* alloc = nullptr;
        u64 fence = 0;
        ID3D12Resource* upload = nullptr;
        u8* uploadCpu = nullptr;
        D3D12_GPU_VIRTUAL_ADDRESS uploadGpu = 0;
        size_t uploadOffset = 0;
        std::vector<IUnknown*> releases;
        u32 tsUsed = 0;
        const char* tsName[kTs] = {};
    } frames[kFramesInFlight];
    static constexpr size_t kUploadSize = 24 << 20;

    ID3D12Fence* fence = nullptr;
    u64 fenceValue = 0;
    HANDLE fenceEvent = nullptr;
    ID3D12Resource* backBuffers[kBackBuffers] = {};
    D3D12_RESOURCE_STATES backState[kBackBuffers] = {};
    u32 backRtv[kBackBuffers] = {};

    ID3D12DescriptorHeap* srvCpuHeap = nullptr;   // non shader-visible staging
    ID3D12DescriptorHeap* srvGpuHeap = nullptr;   // shader-visible ring
    ID3D12DescriptorHeap* rtvHeap = nullptr;
    ID3D12DescriptorHeap* dsvHeap = nullptr;
    D3D12_CPU_DESCRIPTOR_HANDLE srvCpuStart{}, srvGpuCpuStart{}, rtvStart{}, dsvStart{};
    D3D12_GPU_DESCRIPTOR_HANDLE srvGpuStart{};
    u32 srvInc = 0, rtvInc = 0, dsvInc = 0;
    u32 srvCount = 1, rtvCount = 0, dsvCount = 0;   // srv slot 0 = null descriptor
    std::vector<u32> srvFree, rtvFree, dsvFree;
    static constexpr u32 kSrvCpu = 1024, kSrvGpuPerFrame = 32768, kRtv = 128, kDsv = 32;
    u32 gpuRingUsed = 0;
    // tables already copied this frame (most draws bind one of a few identical sets): reuse them
    struct TableCache { u32 s[kTableSize]; D3D12_GPU_DESCRIPTOR_HANDLE h; };
    TableCache tableCache[16]; u32 tableCacheN = 0, tableCacheNext = 0; bool ringWarned = false;

    std::vector<D3D12_RESOURCE_BARRIER> pending;

    ID3D12CommandAllocator* immAlloc = nullptr;
    ID3D12GraphicsCommandList* immList = nullptr;
    std::vector<ID3D12Resource*> immUploads;

    // GPU timing
    ID3D12QueryHeap* queryHeap = nullptr;
    ID3D12Resource* queryReadback = nullptr;
    u64 tsFreq = 0;

    HMODULE compilerDll = nullptr;
    pD3DCompile compileFn = nullptr;
#endif
};
extern Gfx g_gfx;
