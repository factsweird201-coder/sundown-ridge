// Minimal D3D12 smoke test: device, flip swapchain, root signature, DXBC PSO,
// constant buffer, depth buffer. Draws a spinning triangle for N seconds.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <d3d12.h>
#include <dxgi1_4.h>
#include <d3dcompiler.h>
#include <cstdio>
#include <cmath>

static FILE* g_log;
#define LOG(...) do { fprintf(g_log, __VA_ARGS__); fputc('\n', g_log); fflush(g_log); } while (0)
#define CHK(x) do { HRESULT _h = (x); if (FAILED(_h)) { LOG("FAIL %s = 0x%08lx (line %d)", #x, (unsigned long)_h, __LINE__); return 1; } } while (0)

static const char* kHLSL = R"(
cbuffer C : register(b0) { float t; float3 pad; };
struct VO { float4 p : SV_Position; float3 c : COLOR; };
VO vs(uint id : SV_VertexID) {
  float a = t + id * 2.0944;
  VO o; o.p = float4(cos(a) * 0.6, sin(a) * 0.6, 0.5, 1);
  o.c = float3(id == 0, id == 1, id == 2); return o;
}
float4 ps(VO i) : SV_Target { return float4(i.c, 1); }
)";

static LRESULT CALLBACK WndProc(HWND h, UINT m, WPARAM w, LPARAM l) {
  if (m == WM_DESTROY) { PostQuitMessage(0); return 0; }
  return DefWindowProcA(h, m, w, l);
}

int main(int argc, char** argv) {
  g_log = fopen("dx12test.log", "w");
  int seconds = argc > 1 ? atoi(argv[1]) : 5;
  WNDCLASSA wc{}; wc.lpfnWndProc = WndProc; wc.hInstance = GetModuleHandleA(nullptr); wc.lpszClassName = "dx12t";
  RegisterClassA(&wc);
  HWND hwnd = CreateWindowExA(0, "dx12t", "D3D12 test", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 100, 100, 800, 600, 0, 0, wc.hInstance, 0);
  RECT rc; GetClientRect(hwnd, &rc); UINT W = rc.right, H = rc.bottom;
  LOG("client %ux%u", W, H);

  IDXGIFactory4* fac; CHK(CreateDXGIFactory1(IID_PPV_ARGS(&fac)));
  IDXGIAdapter1* ad = nullptr;
  for (UINT i = 0; fac->EnumAdapters1(i, &ad) != DXGI_ERROR_NOT_FOUND; i++) {
    DXGI_ADAPTER_DESC1 d; ad->GetDesc1(&d); char n[128]; WideCharToMultiByte(CP_UTF8, 0, d.Description, -1, n, 128, 0, 0);
    LOG("adapter %u: %s vram %llu MB", i, n, (unsigned long long)d.DedicatedVideoMemory >> 20); break;
  }
  ID3D12Device* dev; CHK(D3D12CreateDevice(ad, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&dev)));
  D3D12_COMMAND_QUEUE_DESC qd{}; ID3D12CommandQueue* q; CHK(dev->CreateCommandQueue(&qd, IID_PPV_ARGS(&q)));
  DXGI_SWAP_CHAIN_DESC1 sd{}; sd.Width = W; sd.Height = H; sd.Format = DXGI_FORMAT_R8G8B8A8_UNORM; sd.SampleDesc.Count = 1;
  sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT; sd.BufferCount = 2; sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
  IDXGISwapChain1* sc1; CHK(fac->CreateSwapChainForHwnd(q, hwnd, &sd, nullptr, nullptr, &sc1));
  IDXGISwapChain3* sc; CHK(sc1->QueryInterface(IID_PPV_ARGS(&sc)));

  D3D12_DESCRIPTOR_HEAP_DESC hd{}; hd.NumDescriptors = 2; hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
  ID3D12DescriptorHeap* rtvh; CHK(dev->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&rtvh)));
  UINT rtvInc = dev->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
  D3D12_CPU_DESCRIPTOR_HANDLE rtv0 = rtvh->GetCPUDescriptorHandleForHeapStart();
  ID3D12Resource* bb[2];
  for (int i = 0; i < 2; i++) { CHK(sc->GetBuffer(i, IID_PPV_ARGS(&bb[i]))); D3D12_CPU_DESCRIPTOR_HANDLE h{rtv0.ptr + i * rtvInc}; dev->CreateRenderTargetView(bb[i], nullptr, h); }

  D3D12_ROOT_PARAMETER rp{}; rp.ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV; rp.Descriptor.ShaderRegister = 0; rp.ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
  D3D12_ROOT_SIGNATURE_DESC rsd{}; rsd.NumParameters = 1; rsd.pParameters = &rp;
  ID3DBlob *rsb, *err = nullptr; CHK(D3D12SerializeRootSignature(&rsd, D3D_ROOT_SIGNATURE_VERSION_1, &rsb, &err));
  ID3D12RootSignature* rs; CHK(dev->CreateRootSignature(0, rsb->GetBufferPointer(), rsb->GetBufferSize(), IID_PPV_ARGS(&rs)));
  ID3DBlob *vsb, *psb;
  if (FAILED(D3DCompile(kHLSL, strlen(kHLSL), "t", 0, 0, "vs", "vs_5_0", 0, 0, &vsb, &err))) { LOG("vs err %s", err ? (char*)err->GetBufferPointer() : "?"); return 1; }
  if (FAILED(D3DCompile(kHLSL, strlen(kHLSL), "t", 0, 0, "ps", "ps_5_0", 0, 0, &psb, &err))) { LOG("ps err %s", err ? (char*)err->GetBufferPointer() : "?"); return 1; }
  LOG("shaders compiled: vs %zu ps %zu bytes", vsb->GetBufferSize(), psb->GetBufferSize());
  D3D12_GRAPHICS_PIPELINE_STATE_DESC pd{}; pd.pRootSignature = rs;
  pd.VS = {vsb->GetBufferPointer(), vsb->GetBufferSize()}; pd.PS = {psb->GetBufferPointer(), psb->GetBufferSize()};
  pd.BlendState.RenderTarget[0].RenderTargetWriteMask = 15; pd.SampleMask = ~0u;
  pd.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID; pd.RasterizerState.CullMode = D3D12_CULL_MODE_NONE; pd.RasterizerState.DepthClipEnable = TRUE;
  pd.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE; pd.NumRenderTargets = 1; pd.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM; pd.SampleDesc.Count = 1;
  ID3D12PipelineState* pso; CHK(dev->CreateGraphicsPipelineState(&pd, IID_PPV_ARGS(&pso)));

  D3D12_HEAP_PROPERTIES up{}; up.Type = D3D12_HEAP_TYPE_UPLOAD;
  D3D12_RESOURCE_DESC bd{}; bd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER; bd.Width = 256; bd.Height = 1; bd.DepthOrArraySize = 1; bd.MipLevels = 1; bd.SampleDesc.Count = 1; bd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
  ID3D12Resource* cb; CHK(dev->CreateCommittedResource(&up, D3D12_HEAP_FLAG_NONE, &bd, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&cb)));
  float* cbp; CHK(cb->Map(0, nullptr, (void**)&cbp));

  ID3D12CommandAllocator* ca; CHK(dev->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&ca)));
  ID3D12GraphicsCommandList* cl; CHK(dev->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, ca, nullptr, IID_PPV_ARGS(&cl))); cl->Close();
  ID3D12Fence* fence; UINT64 fv = 0; CHK(dev->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence)));
  HANDLE ev = CreateEventA(0, 0, 0, 0);

  DWORD start = GetTickCount(); int frames = 0;
  MSG msg{};
  while (GetTickCount() - start < (DWORD)seconds * 1000) {
    while (PeekMessageA(&msg, 0, 0, 0, PM_REMOVE)) { TranslateMessage(&msg); DispatchMessageA(&msg); }
    if (msg.message == WM_QUIT) break;
    cbp[0] = (GetTickCount() - start) / 1000.0f;
    UINT bi = sc->GetCurrentBackBufferIndex();
    ca->Reset(); cl->Reset(ca, pso);
    D3D12_RESOURCE_BARRIER b{}; b.Transition.pResource = bb[bi]; b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    b.Transition.StateBefore = D3D12_RESOURCE_STATE_PRESENT; b.Transition.StateAfter = D3D12_RESOURCE_STATE_RENDER_TARGET; cl->ResourceBarrier(1, &b);
    D3D12_CPU_DESCRIPTOR_HANDLE h{rtv0.ptr + bi * rtvInc};
    float clr[4] = {0.05f, 0.08f, 0.15f, 1}; cl->ClearRenderTargetView(h, clr, 0, nullptr);
    cl->OMSetRenderTargets(1, &h, FALSE, nullptr);
    D3D12_VIEWPORT vp{0, 0, (float)W, (float)H, 0, 1}; D3D12_RECT sr{0, 0, (LONG)W, (LONG)H};
    cl->RSSetViewports(1, &vp); cl->RSSetScissorRects(1, &sr);
    cl->SetGraphicsRootSignature(rs); cl->SetGraphicsRootConstantBufferView(0, cb->GetGPUVirtualAddress());
    cl->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST); cl->DrawInstanced(3, 1, 0, 0);
    b.Transition.StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET; b.Transition.StateAfter = D3D12_RESOURCE_STATE_PRESENT; cl->ResourceBarrier(1, &b);
    cl->Close(); ID3D12CommandList* lists[] = {cl}; q->ExecuteCommandLists(1, lists);
    sc->Present(1, 0);
    q->Signal(fence, ++fv); if (fence->GetCompletedValue() < fv) { fence->SetEventOnCompletion(fv, ev); WaitForSingleObject(ev, INFINITE); }
    frames++;
  }
  LOG("OK frames=%d fps=%.1f", frames, frames * 1000.0 / (GetTickCount() - start));
  return 0;
}
