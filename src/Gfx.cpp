#include "Gfx.h"

Gfx g_gfx;

static D3D12_RESOURCE_DESC BufferDesc(u64 size) {
    D3D12_RESOURCE_DESC d{};
    d.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    d.Width = size; d.Height = 1; d.DepthOrArraySize = 1; d.MipLevels = 1;
    d.SampleDesc.Count = 1; d.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    return d;
}
static D3D12_HEAP_PROPERTIES HeapProps(D3D12_HEAP_TYPE t) { D3D12_HEAP_PROPERTIES p{}; p.Type = t; return p; }

bool Gfx::Init(HWND hwnd, u32 w, u32 h) {
    width = w; height = h;
    HRCHECK(CreateDXGIFactory1(IID_PPV_ARGS(&factory)));

    // Pick the adapter with the most dedicated memory that supports D3D12.
    IDXGIAdapter1* best = nullptr; u64 bestMem = 0;
    IDXGIAdapter1* ad = nullptr;
    for (UINT i = 0; factory->EnumAdapters1(i, &ad) != DXGI_ERROR_NOT_FOUND; i++) {
        DXGI_ADAPTER_DESC1 d; ad->GetDesc1(&d);
        bool sw = (d.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) != 0;
        if (!sw && SUCCEEDED(D3D12CreateDevice(ad, D3D_FEATURE_LEVEL_11_0, __uuidof(ID3D12Device), nullptr))) {
            if (!best || d.DedicatedVideoMemory > bestMem) { SafeRelease(best); best = ad; bestMem = d.DedicatedVideoMemory; continue; }
        }
        ad->Release();
    }
    if (!best) Fatal("No Direct3D 12 capable GPU was found.\nThis game needs a DirectX 12 graphics card (feature level 11_0+).");
    {
        DXGI_ADAPTER_DESC1 d; best->GetDesc1(&d);
        char n[256]; WideCharToMultiByte(CP_UTF8, 0, d.Description, -1, n, sizeof n, nullptr, nullptr);
        adapterName = n; adapterVram = d.DedicatedVideoMemory;
        LOG("GPU: %s (%llu MB)", n, (unsigned long long)(adapterVram >> 20));
    }
    HRCHECK(D3D12CreateDevice(best, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&dev)));
    best->Release();

    D3D12_COMMAND_QUEUE_DESC qd{}; qd.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
    HRCHECK(dev->CreateCommandQueue(&qd, IID_PPV_ARGS(&queue)));

    // Tearing support (for uncapped frame rate with vsync off).
    IDXGIFactory5* f5 = nullptr;
    if (SUCCEEDED(factory->QueryInterface(IID_PPV_ARGS(&f5)))) {
        BOOL allow = FALSE;
        if (SUCCEEDED(f5->CheckFeatureSupport(DXGI_FEATURE_PRESENT_ALLOW_TEARING, &allow, sizeof allow))) tearingSupported = allow;
        f5->Release();
    }

    DXGI_SWAP_CHAIN_DESC1 sd{};
    sd.Width = w; sd.Height = h; sd.Format = backFormat; sd.SampleDesc.Count = 1;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT; sd.BufferCount = kBackBuffers;
    sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    sd.Flags = tearingSupported ? DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING : 0;
    IDXGISwapChain1* sc1 = nullptr;
    HRCHECK(factory->CreateSwapChainForHwnd(queue, hwnd, &sd, nullptr, nullptr, &sc1));
    HRCHECK(sc1->QueryInterface(IID_PPV_ARGS(&swap)));
    sc1->Release();
    factory->MakeWindowAssociation(hwnd, DXGI_MWA_NO_ALT_ENTER);

    // Descriptor heaps
    D3D12_DESCRIPTOR_HEAP_DESC hd{};
    hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV; hd.NumDescriptors = kSrvCpu;
    HRCHECK(dev->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&srvCpuHeap)));
    hd.NumDescriptors = kSrvGpuPerFrame * kFramesInFlight; hd.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    HRCHECK(dev->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&srvGpuHeap)));
    hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV; hd.NumDescriptors = kRtv; hd.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
    HRCHECK(dev->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&rtvHeap)));
    hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_DSV; hd.NumDescriptors = kDsv;
    HRCHECK(dev->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&dsvHeap)));
    srvInc = dev->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    rtvInc = dev->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
    dsvInc = dev->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_DSV);
    srvCpuStart = srvCpuHeap->GetCPUDescriptorHandleForHeapStart();
    srvGpuCpuStart = srvGpuHeap->GetCPUDescriptorHandleForHeapStart();
    srvGpuStart = srvGpuHeap->GetGPUDescriptorHandleForHeapStart();
    rtvStart = rtvHeap->GetCPUDescriptorHandleForHeapStart();
    dsvStart = dsvHeap->GetCPUDescriptorHandleForHeapStart();

    // Slot 0: a null 2D texture SRV used for unbound table entries.
    D3D12_SHADER_RESOURCE_VIEW_DESC nd{};
    nd.Format = DXGI_FORMAT_R8G8B8A8_UNORM; nd.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    nd.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING; nd.Texture2D.MipLevels = 1;
    dev->CreateShaderResourceView(nullptr, &nd, SrvCpu(0));

    for (u32 i = 0; i < kFramesInFlight; i++) {
        Frame& f = frames[i];
        HRCHECK(dev->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&f.alloc)));
        auto hp = HeapProps(D3D12_HEAP_TYPE_UPLOAD); auto bd = BufferDesc(kUploadSize);
        HRCHECK(dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &bd, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&f.upload)));
        D3D12_RANGE none{0, 0};
        HRCHECK(f.upload->Map(0, &none, (void**)&f.uploadCpu));
        f.uploadGpu = f.upload->GetGPUVirtualAddress();
    }
    HRCHECK(dev->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, frames[0].alloc, nullptr, IID_PPV_ARGS(&cl)));
    cl->Close();
    HRCHECK(dev->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence)));
    fenceEvent = CreateEventA(nullptr, FALSE, FALSE, nullptr);

    HRCHECK(dev->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&immAlloc)));
    HRCHECK(dev->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, immAlloc, nullptr, IID_PPV_ARGS(&immList)));
    immList->Close();

    // Timestamp queries (optional; some translation layers lack them).
    D3D12_QUERY_HEAP_DESC qh{}; qh.Type = D3D12_QUERY_HEAP_TYPE_TIMESTAMP; qh.Count = kTs * kFramesInFlight;
    if (SUCCEEDED(dev->CreateQueryHeap(&qh, IID_PPV_ARGS(&queryHeap))) && SUCCEEDED(queue->GetTimestampFrequency(&tsFreq))) {
        auto hp = HeapProps(D3D12_HEAP_TYPE_READBACK); auto bd = BufferDesc(8 * kTs * kFramesInFlight);
        if (FAILED(dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &bd, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&queryReadback))))
            SafeRelease(queryHeap);
    } else SafeRelease(queryHeap);

    const char* dlls[] = {"d3dcompiler_47.dll", "d3dcompiler_46.dll", "d3dcompiler_43.dll"};
    for (auto n : dlls) {
        if ((compilerDll = LoadLibraryA(n))) { compileFn = (pD3DCompile)GetProcAddress(compilerDll, "D3DCompile"); if (compileFn) { LOG("Shader compiler: %s", n); break; } }
    }
    if (!compileFn) Fatal("Could not load d3dcompiler_47.dll (HLSL compiler).");

    CreateBackBuffers();
    return true;
}

void Gfx::CreateBackBuffers() {
    for (u32 i = 0; i < kBackBuffers; i++) {
        HRCHECK(swap->GetBuffer(i, IID_PPV_ARGS(&backBuffers[i])));
        backRtv[i] = i;  // RTV slots 0..2 reserved for the swapchain
        dev->CreateRenderTargetView(backBuffers[i], nullptr, RtvCpu(i));
        backState[i] = D3D12_RESOURCE_STATE_PRESENT;
    }
    if (rtvCount < kBackBuffers) rtvCount = kBackBuffers;
    backIndex = swap->GetCurrentBackBufferIndex();
}

void Gfx::Resize(u32 w, u32 h) {
    if (w == 0 || h == 0 || (w == width && h == height)) return;
    WaitIdle();
    for (u32 i = 0; i < kBackBuffers; i++) SafeRelease(backBuffers[i]);
    HRCHECK(swap->ResizeBuffers(kBackBuffers, w, h, backFormat, tearingSupported ? DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING : 0));
    width = w; height = h;
    CreateBackBuffers();
    LOG("Resized to %ux%u", w, h);
}

void Gfx::WaitIdle() {
    queue->Signal(fence, ++fenceValue);
    if (fence->GetCompletedValue() < fenceValue) { fence->SetEventOnCompletion(fenceValue, fenceEvent); WaitForSingleObject(fenceEvent, INFINITE); }
    for (auto& f : frames) { for (auto* o : f.releases) o->Release(); f.releases.clear(); }
}

void Gfx::BeginFrame() {
    Frame& f = frames[frameIndex];
    if (fence->GetCompletedValue() < f.fence) { fence->SetEventOnCompletion(f.fence, fenceEvent); WaitForSingleObject(fenceEvent, INFINITE); }
    for (auto* o : f.releases) o->Release();
    f.releases.clear();
    if (queryHeap && frameCount >= kFramesInFlight && f.tsUsed >= 2) {
        u64* ts = nullptr; D3D12_RANGE r{frameIndex * kTs * 8, (frameIndex + 1) * kTs * 8};
        if (SUCCEEDED(queryReadback->Map(0, &r, (void**)&ts))) {
            const u64* t = ts + frameIndex * kTs;
            double toMs = 1000.0 / double(tsFreq);
            if (t[f.tsUsed - 1] > t[0]) gpuMs = Lerp(gpuMs, float(double(t[f.tsUsed - 1] - t[0]) * toMs), 0.1f);
            passCount = f.tsUsed - 1;
            for (u32 i = 1; i < f.tsUsed; i++) {
                float ms = t[i] >= t[i - 1] ? float(double(t[i] - t[i - 1]) * toMs) : 0.0f;
                if (passName[i - 1] != f.tsName[i]) passMs[i - 1] = ms;
                passName[i - 1] = f.tsName[i];
                passMs[i - 1] = Lerp(passMs[i - 1], ms, 0.05f);
            }
            D3D12_RANGE none{0, 0}; queryReadback->Unmap(0, &none);
        }
    }
    f.uploadOffset = 0;
    gpuRingUsed = 0; tableCacheN = 0; tableCacheNext = 0;
    HRCHECK(f.alloc->Reset());
    HRCHECK(cl->Reset(f.alloc, nullptr));
    ID3D12DescriptorHeap* heaps[] = {srvGpuHeap};
    cl->SetDescriptorHeaps(1, heaps);
    f.tsUsed = 0;
    Timestamp("start");
    backIndex = swap->GetCurrentBackBufferIndex();
}

void Gfx::Timestamp(const char* name) {
    Frame& f = frames[frameIndex];
    if (!queryHeap || f.tsUsed >= kTs) return;
    cl->EndQuery(queryHeap, D3D12_QUERY_TYPE_TIMESTAMP, frameIndex * kTs + f.tsUsed);
    f.tsName[f.tsUsed++] = name;
}

void Gfx::EndFrame(bool vsync) {
    TransitionBackBuffer(D3D12_RESOURCE_STATE_PRESENT);
    FlushBarriers();
    if (queryHeap) {
        Timestamp("present");
        Frame& f = frames[frameIndex];
        cl->ResolveQueryData(queryHeap, D3D12_QUERY_TYPE_TIMESTAMP, frameIndex * kTs, f.tsUsed, queryReadback, frameIndex * kTs * 8);
    }
    HRCHECK(cl->Close());
    ID3D12CommandList* lists[] = {cl};
    queue->ExecuteCommandLists(1, lists);
    UINT flags = (!vsync && tearingSupported) ? DXGI_PRESENT_ALLOW_TEARING : 0;
    HRESULT hr = swap->Present(vsync ? 1 : 0, flags);
    if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET)
        Fatal("The graphics device was removed (0x%08lX). Reason: 0x%08lX", (unsigned long)hr, (unsigned long)dev->GetDeviceRemovedReason());
    queue->Signal(fence, ++fenceValue);
    frames[frameIndex].fence = fenceValue;
    frameIndex = (frameIndex + 1) % kFramesInFlight;
    frameCount++;
}

void Gfx::Shutdown() {
    if (!dev) return;
    WaitIdle();
    for (auto& f : frames) { SafeRelease(f.alloc); SafeRelease(f.upload); }
    for (auto& b : backBuffers) SafeRelease(b);
    SafeRelease(cl); SafeRelease(immList); SafeRelease(immAlloc);
    SafeRelease(srvCpuHeap); SafeRelease(srvGpuHeap); SafeRelease(rtvHeap); SafeRelease(dsvHeap);
    SafeRelease(queryHeap); SafeRelease(queryReadback);
    SafeRelease(fence); SafeRelease(swap); SafeRelease(queue); SafeRelease(dev); SafeRelease(factory);
}

// ------------------------------------------------------------ descriptors
u32 Gfx::AllocSrvSlot() {
    if (!srvFree.empty()) return Pop(srvFree);
    if (srvCount >= kSrvCpu) Fatal("Out of SRV descriptors");
    return srvCount++;
}

D3D12_GPU_DESCRIPTOR_HANDLE Gfx::BindTable(const u32* slots, u32 count) {
    u32 res[kTableSize];
    for (u32 i = 0; i < kTableSize; i++) {
        u32 s = i < count ? slots[i] : (i >= 8 ? tableTail[i - 8] : kInvalid);
        res[i] = s == kInvalid ? 0 : s;
    }
    for (u32 c = 0; c < tableCacheN; c++)
        if (memcmp(tableCache[c].s, res, sizeof res) == 0) return tableCache[c].h;
    if (gpuRingUsed + kTableSize > kSrvGpuPerFrame) {
        // never crash the game over this: draw with the last table (a glitch at worst) and say so once
        if (!ringWarned) { LOG("Descriptor ring full (%u tables this frame)", gpuRingUsed / kTableSize); ringWarned = true; }
        gpuRingUsed = kSrvGpuPerFrame - kTableSize;
    }
    u32 base = frameIndex * kSrvGpuPerFrame + gpuRingUsed;
    for (u32 i = 0; i < kTableSize; i++) {
        D3D12_CPU_DESCRIPTOR_HANDLE dst{srvGpuCpuStart.ptr + (SIZE_T)(base + i) * srvInc};
        dev->CopyDescriptorsSimple(1, dst, SrvCpu(res[i]), D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    }
    gpuRingUsed += kTableSize;
    D3D12_GPU_DESCRIPTOR_HANDLE h{srvGpuStart.ptr + (u64)base * srvInc};
    TableCache& tc = tableCache[tableCacheNext]; tableCacheNext = (tableCacheNext + 1) % 16; tableCacheN = std::min(tableCacheN + 1, 16u);
    memcpy(tc.s, res, sizeof res); tc.h = h;
    return h;
}

void Gfx::WriteUploadBufferSrv(u32 slot, const UploadAlloc& a, u32 numFloat4) {
    Frame& f = frames[frameIndex];
    D3D12_SHADER_RESOURCE_VIEW_DESC sd{};
    sd.Format = DXGI_FORMAT_R32G32B32A32_FLOAT; sd.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;
    sd.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    sd.Buffer.FirstElement = (a.gpu - f.uploadGpu) / 16; sd.Buffer.NumElements = std::max(1u, numFloat4);
    dev->CreateShaderResourceView(f.upload, &sd, SrvCpu(slot));
}

UploadAlloc Gfx::Upload(size_t size, size_t align) {
    Frame& f = frames[frameIndex];
    size_t off = (f.uploadOffset + align - 1) & ~(align - 1);
    if (off + size > kUploadSize) Fatal("Per-frame upload buffer overflow (%zu bytes requested)", size);
    f.uploadOffset = off + size;
    return {f.uploadCpu + off, f.uploadGpu + off};
}

// ------------------------------------------------------------ resources
void Gfx::ImmediateBegin() {
    HRCHECK(immAlloc->Reset());
    HRCHECK(immList->Reset(immAlloc, nullptr));
}

void Gfx::ImmediateEnd() {
    HRCHECK(immList->Close());
    ID3D12CommandList* l[] = {immList};
    queue->ExecuteCommandLists(1, l);
    WaitIdle();
    for (auto* u : immUploads) u->Release();
    immUploads.clear();
}

GpuBuffer Gfx::CreateStaticBuffer(const void* data, u32 size) {
    GpuBuffer b; b.size = size;
    auto hpD = HeapProps(D3D12_HEAP_TYPE_DEFAULT), hpU = HeapProps(D3D12_HEAP_TYPE_UPLOAD);
    auto bd = BufferDesc(size);
    HRCHECK(dev->CreateCommittedResource(&hpD, D3D12_HEAP_FLAG_NONE, &bd, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&b.res)));
    ID3D12Resource* up = nullptr;
    HRCHECK(dev->CreateCommittedResource(&hpU, D3D12_HEAP_FLAG_NONE, &bd, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&up)));
    void* p; D3D12_RANGE none{0, 0};
    HRCHECK(up->Map(0, &none, &p)); memcpy(p, data, size); up->Unmap(0, nullptr);
    ImmediateBegin();
    immList->CopyBufferRegion(b.res, 0, up, 0, size);
    D3D12_RESOURCE_BARRIER br{}; br.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    br.Transition.pResource = b.res; br.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    br.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
    br.Transition.StateAfter = D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER | D3D12_RESOURCE_STATE_INDEX_BUFFER | D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
    immList->ResourceBarrier(1, &br);
    immUploads.push_back(up);
    ImmediateEnd();
    b.va = b.res->GetGPUVirtualAddress();
    return b;
}

Texture Gfx::CreateTexture2D(u32 w, u32 h, DXGI_FORMAT fmt, const void* pixels, u32 rowPitch, u32 bpp, u32 mips, u32 layers) {
    Texture t; t.w = w; t.h = h; t.fmt = fmt;
    mips = std::max(1u, std::min(mips, 16u));
    layers = std::max(1u, layers);
    const u32 subs = mips * layers;
    D3D12_RESOURCE_DESC td{};
    td.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D; td.Width = w; td.Height = h; td.DepthOrArraySize = (UINT16)layers;
    td.MipLevels = (UINT16)mips; td.Format = fmt; td.SampleDesc.Count = 1;
    auto hpD = HeapProps(D3D12_HEAP_TYPE_DEFAULT);
    HRCHECK(dev->CreateCommittedResource(&hpD, D3D12_HEAP_FLAG_NONE, &td, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&t.res)));
    std::vector<D3D12_PLACED_SUBRESOURCE_FOOTPRINT> fp(subs); std::vector<UINT> rows(subs); std::vector<UINT64> rowSize(subs); UINT64 total;
    dev->GetCopyableFootprints(&td, 0, subs, 0, fp.data(), rows.data(), rowSize.data(), &total);
    auto hpU = HeapProps(D3D12_HEAP_TYPE_UPLOAD); auto bd = BufferDesc(total);
    ID3D12Resource* up = nullptr;
    HRCHECK(dev->CreateCommittedResource(&hpU, D3D12_HEAP_FLAG_NONE, &bd, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&up)));
    u8* p; D3D12_RANGE none{0, 0};
    HRCHECK(up->Map(0, &none, (void**)&p));
    // source layout: layer-major, each layer a full mip chain, tightly packed after mip 0
    const u8* srcPx = (const u8*)pixels;
    for (u32 l = 0; l < layers; l++)
        for (u32 m = 0; m < mips; m++) {
            u32 sI = l * mips + m;
            u32 mw = std::max(1u, w >> m), mh = std::max(1u, h >> m);
            u32 pitch = (m == 0 && layers == 1) ? rowPitch : mw * bpp;
            for (u32 y = 0; y < rows[sI] && y < mh; y++) memcpy(p + fp[sI].Offset + (u64)y * fp[sI].Footprint.RowPitch, srcPx + (u64)y * pitch, (size_t)mw * bpp);
            srcPx += (u64)pitch * mh;
        }
    up->Unmap(0, nullptr);
    ImmediateBegin();
    for (u32 sI = 0; sI < subs; sI++) {
        D3D12_TEXTURE_COPY_LOCATION dst{}, src{};
        dst.pResource = t.res; dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX; dst.SubresourceIndex = sI;
        src.pResource = up; src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT; src.PlacedFootprint = fp[sI];
        immList->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
    }
    D3D12_RESOURCE_BARRIER br{}; br.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    br.Transition.pResource = t.res; br.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    br.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
    br.Transition.StateAfter = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
    immList->ResourceBarrier(1, &br);
    immUploads.push_back(up);
    ImmediateEnd();
    t.state = br.Transition.StateAfter;
    t.srv = AllocSrvSlot();
    D3D12_SHADER_RESOURCE_VIEW_DESC sd{};
    sd.Format = fmt;
    sd.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    if (layers > 1) {
        sd.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DARRAY;
        sd.Texture2DArray.MipLevels = mips; sd.Texture2DArray.ArraySize = layers;
    } else {
        sd.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D; sd.Texture2D.MipLevels = mips;
    }
    dev->CreateShaderResourceView(t.res, &sd, SrvCpu(t.srv));
    return t;
}

Texture Gfx::CreateTexture3D(u32 w, u32 h, u32 d, DXGI_FORMAT fmt, const void* pixels, u32 bpp) {
    Texture t; t.w = w; t.h = h; t.fmt = fmt;
    D3D12_RESOURCE_DESC td{};
    td.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE3D; td.Width = w; td.Height = h; td.DepthOrArraySize = (UINT16)d;
    td.MipLevels = 1; td.Format = fmt; td.SampleDesc.Count = 1;
    auto hpD = HeapProps(D3D12_HEAP_TYPE_DEFAULT);
    HRCHECK(dev->CreateCommittedResource(&hpD, D3D12_HEAP_FLAG_NONE, &td, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&t.res)));
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT fp; UINT rows; UINT64 rowSize, total;
    dev->GetCopyableFootprints(&td, 0, 1, 0, &fp, &rows, &rowSize, &total);
    auto hpU = HeapProps(D3D12_HEAP_TYPE_UPLOAD); auto bd = BufferDesc(total);
    ID3D12Resource* up = nullptr;
    HRCHECK(dev->CreateCommittedResource(&hpU, D3D12_HEAP_FLAG_NONE, &bd, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&up)));
    u8* p; D3D12_RANGE none{0, 0};
    HRCHECK(up->Map(0, &none, (void**)&p));
    const u8* src = (const u8*)pixels;
    u64 slice = (u64)fp.Footprint.RowPitch * rows;
    for (u32 z = 0; z < d; z++)
        for (u32 y = 0; y < h; y++)
            memcpy(p + fp.Offset + z * slice + (u64)y * fp.Footprint.RowPitch, src + ((u64)z * h + y) * w * bpp, (size_t)w * bpp);
    up->Unmap(0, nullptr);
    ImmediateBegin();
    D3D12_TEXTURE_COPY_LOCATION dst{}, sl{};
    dst.pResource = t.res; dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX; dst.SubresourceIndex = 0;
    sl.pResource = up; sl.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT; sl.PlacedFootprint = fp;
    immList->CopyTextureRegion(&dst, 0, 0, 0, &sl, nullptr);
    D3D12_RESOURCE_BARRIER br{}; br.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    br.Transition.pResource = t.res; br.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    br.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
    br.Transition.StateAfter = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
    immList->ResourceBarrier(1, &br);
    immUploads.push_back(up);
    ImmediateEnd();
    t.state = br.Transition.StateAfter;
    t.srv = AllocSrvSlot();
    D3D12_SHADER_RESOURCE_VIEW_DESC sd{};
    sd.Format = fmt; sd.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    sd.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE3D; sd.Texture3D.MipLevels = 1;
    dev->CreateShaderResourceView(t.res, &sd, SrvCpu(t.srv));
    return t;
}

Texture Gfx::CreateRenderTarget(u32 w, u32 h, DXGI_FORMAT fmt, const float clear[4]) {
    Texture t; t.w = w; t.h = h; t.fmt = fmt;
    memcpy(t.clear, clear, sizeof t.clear);
    D3D12_RESOURCE_DESC td{};
    td.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D; td.Width = w; td.Height = h; td.DepthOrArraySize = 1;
    td.MipLevels = 1; td.Format = fmt; td.SampleDesc.Count = 1; td.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    D3D12_CLEAR_VALUE cv{}; cv.Format = fmt; memcpy(cv.Color, clear, 16);
    auto hp = HeapProps(D3D12_HEAP_TYPE_DEFAULT);
    t.state = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
    HRCHECK(dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &td, t.state, &cv, IID_PPV_ARGS(&t.res)));
    t.rtv = AllocRtv();
    if (t.rtv >= kRtv) Fatal("Out of RTV descriptors");
    dev->CreateRenderTargetView(t.res, nullptr, RtvCpu(t.rtv));
    t.srv = AllocSrvSlot();
    dev->CreateShaderResourceView(t.res, nullptr, SrvCpu(t.srv));
    return t;
}

Texture Gfx::CreateDepth(u32 w, u32 h, DXGI_FORMAT fmt, bool shaderVisible) {
    // Typeless resource so it can be both a DSV and an SRV.
    Texture t; t.w = w; t.h = h; t.fmt = fmt; t.clear[0] = 1.0f;
    DXGI_FORMAT resFmt = fmt, srvFmt = fmt;
    if (fmt == DXGI_FORMAT_D32_FLOAT) { resFmt = DXGI_FORMAT_R32_TYPELESS; srvFmt = DXGI_FORMAT_R32_FLOAT; }
    else if (fmt == DXGI_FORMAT_D16_UNORM) { resFmt = DXGI_FORMAT_R16_TYPELESS; srvFmt = DXGI_FORMAT_R16_UNORM; }
    D3D12_RESOURCE_DESC td{};
    td.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D; td.Width = w; td.Height = h; td.DepthOrArraySize = 1;
    td.MipLevels = 1; td.Format = shaderVisible ? resFmt : fmt; td.SampleDesc.Count = 1; td.Flags = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;
    D3D12_CLEAR_VALUE cv{}; cv.Format = fmt; cv.DepthStencil.Depth = 1.0f;
    auto hp = HeapProps(D3D12_HEAP_TYPE_DEFAULT);
    t.state = D3D12_RESOURCE_STATE_DEPTH_WRITE;
    HRCHECK(dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &td, t.state, &cv, IID_PPV_ARGS(&t.res)));
    t.dsv = AllocDsv();
    if (t.dsv >= kDsv) Fatal("Out of DSV descriptors");
    D3D12_DEPTH_STENCIL_VIEW_DESC dd{}; dd.Format = fmt; dd.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2D;
    dev->CreateDepthStencilView(t.res, &dd, DsvCpu(t.dsv));
    if (shaderVisible) {
        t.srv = AllocSrvSlot();
        D3D12_SHADER_RESOURCE_VIEW_DESC sd{};
        sd.Format = srvFmt; sd.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        sd.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING; sd.Texture2D.MipLevels = 1;
        dev->CreateShaderResourceView(t.res, &sd, SrvCpu(t.srv));
    }
    return t;
}

void Gfx::DeferRelease(IUnknown* obj) { if (obj) frames[frameIndex].releases.push_back(obj); }

void Gfx::Destroy(Texture& t) {
    if (t.res) DeferRelease(t.res);
    if (t.srv != kInvalid && t.srv != 0) srvFree.push_back(t.srv);
    if (t.rtv != kInvalid) rtvFree.push_back(t.rtv);
    if (t.dsv != kInvalid) dsvFree.push_back(t.dsv);
    t = Texture{};
}

void Gfx::Destroy(GpuBuffer& b) { if (b.res) DeferRelease(b.res); b = GpuBuffer{}; }

void Gfx::Transition(Texture& t, D3D12_RESOURCE_STATES to) {
    if (t.state == to) return;
    D3D12_RESOURCE_BARRIER b{}; b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Transition.pResource = t.res; b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    b.Transition.StateBefore = t.state; b.Transition.StateAfter = to;
    pending.push_back(b);
    t.state = to;
}

void Gfx::TransitionBackBuffer(D3D12_RESOURCE_STATES to) {
    if (backState[backIndex] == to) return;
    D3D12_RESOURCE_BARRIER b{}; b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Transition.pResource = backBuffers[backIndex]; b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    b.Transition.StateBefore = backState[backIndex]; b.Transition.StateAfter = to;
    pending.push_back(b);
    backState[backIndex] = to;
}

void Gfx::FlushBarriers() {
    if (pending.empty()) return;
    cl->ResourceBarrier((UINT)pending.size(), pending.data());
    pending.clear();
}

void Gfx::SetRenderTargets(Texture* const* rts, u32 count, Texture* depth) {
    D3D12_CPU_DESCRIPTOR_HANDLE h[4];
    for (u32 i = 0; i < count; i++) { Transition(*rts[i], D3D12_RESOURCE_STATE_RENDER_TARGET); h[i] = RtvCpu(rts[i]->rtv); }
    D3D12_CPU_DESCRIPTOR_HANDLE d{};
    if (depth) { Transition(*depth, D3D12_RESOURCE_STATE_DEPTH_WRITE); d = DsvCpu(depth->dsv); }
    FlushBarriers();
    cl->OMSetRenderTargets(count, count ? h : nullptr, FALSE, depth ? &d : nullptr);
    u32 w = count ? rts[0]->w : depth->w, hh = count ? rts[0]->h : depth->h;
    SetViewport(w, hh);
}

void Gfx::SetBackBufferTarget() {
    TransitionBackBuffer(D3D12_RESOURCE_STATE_RENDER_TARGET);
    FlushBarriers();
    D3D12_CPU_DESCRIPTOR_HANDLE h = RtvCpu(backRtv[backIndex]);
    cl->OMSetRenderTargets(1, &h, FALSE, nullptr);
    SetViewport(width, height);
}

void Gfx::SetViewport(u32 w, u32 h) {
    D3D12_VIEWPORT vp{0, 0, (float)w, (float)h, 0, 1};
    D3D12_RECT sr{0, 0, (LONG)w, (LONG)h};
    cl->RSSetViewports(1, &vp);
    cl->RSSetScissorRects(1, &sr);
}

ID3DBlob* Gfx::Compile(const char* src, const char* name, const char* entry, const char* target, const D3D_SHADER_MACRO* defines) {
    ID3DBlob *code = nullptr, *err = nullptr;
    UINT flags = D3DCOMPILE_OPTIMIZATION_LEVEL3;
    HRESULT hr = compileFn(src, strlen(src), name, defines, nullptr, entry, target, flags, 0, &code, &err);
    if (FAILED(hr)) {
        std::string msg = err ? std::string((const char*)err->GetBufferPointer(), err->GetBufferSize()) : "unknown error";
        Fatal("Shader compile failed: %s (%s %s)\n%s", name, entry, target, msg.c_str());
    }
    SafeRelease(err);
    return code;
}

ID3D12PipelineState* Gfx::CreatePipeline(const PipelineDesc& d, ID3D12RootSignature* rs) {
    D3D12_GRAPHICS_PIPELINE_STATE_DESC p{};
    p.pRootSignature = rs;
    p.VS = {d.vs->GetBufferPointer(), d.vs->GetBufferSize()};
    if (d.ps) p.PS = {d.ps->GetBufferPointer(), d.ps->GetBufferSize()};
    for (u32 i = 0; i < 8; i++) {
        auto& b = p.BlendState.RenderTarget[i];
        b.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
        b.BlendOp = b.BlendOpAlpha = D3D12_BLEND_OP_ADD;
        b.SrcBlend = b.SrcBlendAlpha = D3D12_BLEND_ONE; b.DestBlend = b.DestBlendAlpha = D3D12_BLEND_ZERO;
        b.LogicOp = D3D12_LOGIC_OP_NOOP;
        switch (d.blend) {
        case PipelineDesc::Opaque: break;
        case PipelineDesc::Alpha:
            b.BlendEnable = TRUE; b.SrcBlend = D3D12_BLEND_SRC_ALPHA; b.DestBlend = D3D12_BLEND_INV_SRC_ALPHA;
            b.SrcBlendAlpha = D3D12_BLEND_ONE; b.DestBlendAlpha = D3D12_BLEND_INV_SRC_ALPHA; break;
        case PipelineDesc::Additive:
            b.BlendEnable = TRUE; b.SrcBlend = D3D12_BLEND_SRC_ALPHA; b.DestBlend = D3D12_BLEND_ONE;
            b.SrcBlendAlpha = D3D12_BLEND_ZERO; b.DestBlendAlpha = D3D12_BLEND_ONE; break;
        case PipelineDesc::Premultiplied:
            b.BlendEnable = TRUE; b.SrcBlend = D3D12_BLEND_ONE; b.DestBlend = D3D12_BLEND_INV_SRC_ALPHA;
            b.SrcBlendAlpha = D3D12_BLEND_ONE; b.DestBlendAlpha = D3D12_BLEND_INV_SRC_ALPHA; break;
        }
    }
    p.SampleMask = UINT_MAX;
    p.RasterizerState.FillMode = d.wireframe ? D3D12_FILL_MODE_WIREFRAME : D3D12_FILL_MODE_SOLID;
    p.RasterizerState.CullMode = d.cull;
    p.RasterizerState.FrontCounterClockwise = FALSE;
    p.RasterizerState.DepthBias = d.depthBias;
    p.RasterizerState.SlopeScaledDepthBias = d.slopeBias;
    p.RasterizerState.DepthClipEnable = TRUE;
    p.DepthStencilState.DepthEnable = d.depthTest && d.dsFormat != DXGI_FORMAT_UNKNOWN;
    p.DepthStencilState.DepthWriteMask = d.depthWrite ? D3D12_DEPTH_WRITE_MASK_ALL : D3D12_DEPTH_WRITE_MASK_ZERO;
    p.DepthStencilState.DepthFunc = d.depthFunc;
    p.InputLayout = {d.layout, d.layoutCount};
    p.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    p.NumRenderTargets = d.numRT;
    for (u32 i = 0; i < d.numRT; i++) p.RTVFormats[i] = d.rtFormats[i];
    p.DSVFormat = d.dsFormat;
    p.SampleDesc.Count = 1;
    ID3D12PipelineState* pso = nullptr;
    HRCHECK(dev->CreateGraphicsPipelineState(&p, IID_PPV_ARGS(&pso)));
    return pso;
}
