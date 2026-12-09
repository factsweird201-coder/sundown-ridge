// Just enough of the Direct3D 12 surface (types, enums, a command-list look-alike)
// for the renderer to compile unchanged against the WebGPU backend in GfxWeb.cpp.
// Commands are recorded into a flat u32 stream and replayed in JavaScript (web/gfx.js).
#pragma once
#include "win_shim.h"
#include <vector>
#include <string>

typedef uint64_t D3D12_GPU_VIRTUAL_ADDRESS;
struct D3D12_CPU_DESCRIPTOR_HANDLE { size_t ptr; };
struct D3D12_GPU_DESCRIPTOR_HANDLE { uint64_t ptr; };

enum DXGI_FORMAT : uint32_t {
    DXGI_FORMAT_UNKNOWN = 0, DXGI_FORMAT_R32G32B32A32_FLOAT = 2, DXGI_FORMAT_R32G32B32A32_UINT = 3, DXGI_FORMAT_R32G32B32_FLOAT = 6,
    DXGI_FORMAT_R16G16B16A16_FLOAT = 10, DXGI_FORMAT_R32G32_FLOAT = 16, DXGI_FORMAT_R10G10B10A2_UNORM = 24, DXGI_FORMAT_R11G11B10_FLOAT = 26,
    DXGI_FORMAT_R8G8B8A8_UNORM = 28, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB = 29, DXGI_FORMAT_R8G8B8A8_UINT = 30, DXGI_FORMAT_R16G16_FLOAT = 34,
    DXGI_FORMAT_R32_TYPELESS = 39, DXGI_FORMAT_D32_FLOAT = 40, DXGI_FORMAT_R32_FLOAT = 41, DXGI_FORMAT_R32_UINT = 42,
    DXGI_FORMAT_R8G8_UNORM = 49, DXGI_FORMAT_R16_TYPELESS = 53, DXGI_FORMAT_R16_FLOAT = 54, DXGI_FORMAT_D16_UNORM = 55,
    DXGI_FORMAT_R16_UNORM = 56, DXGI_FORMAT_R16_UINT = 57, DXGI_FORMAT_R8_UNORM = 61, DXGI_FORMAT_B8G8R8A8_UNORM = 87,
};
enum D3D12_CULL_MODE { D3D12_CULL_MODE_NONE = 1, D3D12_CULL_MODE_FRONT = 2, D3D12_CULL_MODE_BACK = 3 };
enum D3D12_COMPARISON_FUNC {
    D3D12_COMPARISON_FUNC_NEVER = 1, D3D12_COMPARISON_FUNC_LESS = 2, D3D12_COMPARISON_FUNC_EQUAL = 3, D3D12_COMPARISON_FUNC_LESS_EQUAL = 4,
    D3D12_COMPARISON_FUNC_GREATER = 5, D3D12_COMPARISON_FUNC_NOT_EQUAL = 6, D3D12_COMPARISON_FUNC_GREATER_EQUAL = 7, D3D12_COMPARISON_FUNC_ALWAYS = 8
};
enum D3D12_RESOURCE_STATES : uint32_t {
    D3D12_RESOURCE_STATE_COMMON = 0, D3D12_RESOURCE_STATE_RENDER_TARGET = 0x4, D3D12_RESOURCE_STATE_DEPTH_WRITE = 0x10,
    D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE = 0x40, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE = 0x80,
    D3D12_RESOURCE_STATE_COPY_DEST = 0x400, D3D12_RESOURCE_STATE_COPY_SOURCE = 0x800, D3D12_RESOURCE_STATE_PRESENT = 0,
};
enum D3D12_CLEAR_FLAGS { D3D12_CLEAR_FLAG_DEPTH = 1, D3D12_CLEAR_FLAG_STENCIL = 2 };
enum D3D_PRIMITIVE_TOPOLOGY { D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST = 4 };
enum D3D12_INPUT_CLASSIFICATION { D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA = 0, D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA = 1 };

struct D3D12_INPUT_ELEMENT_DESC {
    const char* SemanticName; UINT SemanticIndex; DXGI_FORMAT Format; UINT InputSlot; UINT AlignedByteOffset;
    D3D12_INPUT_CLASSIFICATION InputSlotClass; UINT InstanceDataStepRate;
};
struct D3D12_VERTEX_BUFFER_VIEW { D3D12_GPU_VIRTUAL_ADDRESS BufferLocation; UINT SizeInBytes; UINT StrideInBytes; };
struct D3D12_INDEX_BUFFER_VIEW { D3D12_GPU_VIRTUAL_ADDRESS BufferLocation; UINT SizeInBytes; DXGI_FORMAT Format; };
struct D3D12_VIEWPORT { float TopLeftX, TopLeftY, Width, Height, MinDepth, MaxDepth; };
typedef RECT D3D12_RECT;
struct D3D_SHADER_MACRO { const char* Name; const char* Definition; };

// "compiled shader": on the web the WGSL is prebuilt, so a blob just names the entry point
struct ID3DBlob : IUnknown { std::string entry; };
struct ID3D12PipelineState : IUnknown { uint32_t id = 0; };
struct ID3D12RootSignature : IUnknown {};
struct ID3D12Resource : IUnknown {};

// command stream opcodes (mirrored in web/gfx.js)
enum WebCmd : uint32_t {
    WC_PIPE = 1, WC_CBV, WC_TABLE, WC_VB, WC_IB, WC_DRAW, WC_DRAWI, WC_CLEARC, WC_CLEARD, WC_VIEWPORT, WC_SCISSOR, WC_TARGETS, WC_TS
};

struct WebCommandList {
    std::vector<uint32_t> s;
    void Put(uint32_t v) { s.push_back(v); }
    void PutF(float f) { uint32_t u; memcpy(&u, &f, 4); s.push_back(u); }
    void PutVA(uint64_t va) { s.push_back((uint32_t)(va >> 32)); s.push_back((uint32_t)va); }

    void SetGraphicsRootSignature(ID3D12RootSignature*) {}
    void IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY) {}
    void SetPipelineState(ID3D12PipelineState* p) { Put(WC_PIPE); Put(p ? p->id : 0); }
    void SetGraphicsRootConstantBufferView(UINT idx, D3D12_GPU_VIRTUAL_ADDRESS va) { Put(WC_CBV); Put(idx); PutVA(va); }
    void SetGraphicsRootDescriptorTable(UINT, D3D12_GPU_DESCRIPTOR_HANDLE h) { Put(WC_TABLE); Put((uint32_t)h.ptr); }
    void IASetVertexBuffers(UINT start, UINT n, const D3D12_VERTEX_BUFFER_VIEW* v) {
        for (UINT i = 0; i < n; i++) { Put(WC_VB); Put(start + i); PutVA(v[i].BufferLocation); Put(v[i].SizeInBytes); Put(v[i].StrideInBytes); }
    }
    void IASetIndexBuffer(const D3D12_INDEX_BUFFER_VIEW* v) { Put(WC_IB); PutVA(v->BufferLocation); Put(v->SizeInBytes); Put(v->Format == DXGI_FORMAT_R16_UINT ? 16 : 32); }
    void DrawInstanced(UINT vc, UINT ic, UINT sv, UINT si) { Put(WC_DRAW); Put(vc); Put(ic); Put(sv); Put(si); }
    void DrawIndexedInstanced(UINT ic, UINT inst, UINT si, int bv, UINT sinst) { Put(WC_DRAWI); Put(ic); Put(inst); Put(si); Put((uint32_t)bv); Put(sinst); }
    void ClearRenderTargetView(D3D12_CPU_DESCRIPTOR_HANDLE, const float c[4], UINT, const D3D12_RECT*) { Put(WC_CLEARC); for (int i = 0; i < 4; i++) PutF(c[i]); }
    void ClearDepthStencilView(D3D12_CPU_DESCRIPTOR_HANDLE, D3D12_CLEAR_FLAGS, float d, uint8_t, UINT, const D3D12_RECT*) { Put(WC_CLEARD); PutF(d); }
    void RSSetViewports(UINT, const D3D12_VIEWPORT* v) { Put(WC_VIEWPORT); PutF(v->TopLeftX); PutF(v->TopLeftY); PutF(v->Width); PutF(v->Height); }
    void RSSetScissorRects(UINT, const D3D12_RECT* r) { Put(WC_SCISSOR); Put(r->left); Put(r->top); Put(r->right - r->left); Put(r->bottom - r->top); }
    // render targets by RTV/DSV handle (ptr = texture id, 0 = none); implemented in GfxWeb.cpp
    void OMSetRenderTargets(UINT n, const D3D12_CPU_DESCRIPTOR_HANDLE* rtv, BOOL, const D3D12_CPU_DESCRIPTOR_HANDLE* dsv) {
        Put(WC_TARGETS); Put(n); for (UINT i = 0; i < n; i++) Put((uint32_t)rtv[i].ptr); Put(dsv ? (uint32_t)dsv->ptr : 0);
    }
};
typedef WebCommandList ID3D12GraphicsCommandList;
