// Each affected frame: copy the back buffer into a texture of our own, shrink the copy to an eighth of the size and blur it there, then draw one full-screen triangle
// back into the back buffer that mixes the sharp copy with the blurred one (a soft haze away from the screen centre), lets the bright parts glow and over-exposes
// for the flash. The work goes on the same command queue that presents the swap chain, ahead of the Present call.
#include "screenfx.h"

#include <MinHook.h>
#include <Windows.h>
#include <d3d12.h>
#include <d3dcompiler.h>
#include <dxgi1_6.h>
#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <mutex>

namespace screenfx {
namespace {
    const char* const kShader = R"(
cbuffer C : register(b0) { float blur; float flash; float aspect; float kind; float2 stride; float bar; float fade; };
Texture2D frame : register(t0);
Texture2D soft : register(t1);                                  // the frame, shrunk and blurred
SamplerState linearClamp : register(s0);
struct V { float4 p : SV_Position; float2 uv : TEXCOORD0; };
V vs(uint id : SV_VertexID) {
    V o;
    o.uv = float2((id << 1) & 2, id & 2);
    o.p = float4(o.uv * float2(2, -2) + float2(-1, 1), 0, 1);
    return o;
}
// shrink: four bilinear taps, one source texel out from the middle on each diagonal (`stride` = one source texel)
float4 down(V i) : SV_Target {
    float3 c = frame.SampleLevel(linearClamp, i.uv + stride * float2(-1, -1), 0).rgb + frame.SampleLevel(linearClamp, i.uv + stride * float2(1, -1), 0).rgb
             + frame.SampleLevel(linearClamp, i.uv + stride * float2(-1, 1), 0).rgb + frame.SampleLevel(linearClamp, i.uv + stride * float2(1, 1), 0).rgb;
    return float4(c * 0.25, 1);
}
// one direction of a Gaussian blur (`stride` = a third of its standard deviation along that direction)
float4 gauss(V i) : SV_Target {
    float3 sum = 0;
    float total = 0;
    for (int k = -8; k <= 8; ++k) {
        float w = exp(-k * k / 18.0);
        sum += frame.SampleLevel(linearClamp, i.uv + stride * k, 0).rgb * w;
        total += w;
    }
    return float4(sum / total, 1);
}
float4 ps(V i) : SV_Target {
    float2 d = i.uv - 0.5;
    float r = length(d * float2(aspect, 1));                    // 0 at the centre, 0.5 at the top and bottom edges
    float edge = smoothstep(0.07, 0.45, r);                     // sharp around the middle, melting gradually into the haze
    float4 base = frame.SampleLevel(linearClamp, i.uv, 0);
    float3 haze = soft.SampleLevel(linearClamp, i.uv, 0).rgb;
    float amount = saturate(blur * 1.7) * edge;
    float3 c = lerp(base.rgb, haze, amount);
    // the dream-like part: light from the blurred picture laid back over it, and the bright parts glowing
    float veil = saturate(blur) * edge;
    float glow = max(flash, veil);
    float knee = kind > 1.5 ? 0.8 : 0.32;
    float3 shine = max(haze - knee, 0.0);
    if (kind > 1.5) c += haze * 0.25 * veil + shine * 1.6 * glow;            // linear HDR (float) buffers
    else if (kind > 0.5) c += haze * 0.08 * veil + shine * 0.7 * glow;       // 10-bit buffers (may carry HDR10)
    else {
        c = 1.0 - (1.0 - saturate(c)) * (1.0 - saturate(haze * 0.45 * veil));     // screen blend: lifts without clipping
        c += shine * 0.8 * glow;
    }
    if (flash > 0.001) {
        // over-exposure: brighten, then wash toward white; strongest away from the centre
        float f = flash * (0.75 + 0.25 * edge);
        if (kind > 1.5) c = c * (1.0 + 3.0 * f) + 0.35 * f;
        else if (kind > 0.5) c = lerp(c * (1.0 + 0.35 * f), 0.68, 0.45 * f);   // stay well below the top of HDR10
        else c = lerp(c * (1.0 + 1.5 * f), 1.0, 0.36 * f);
    }
    // letterbox: `bar` = the height of each bar as a part of the picture's, its edge softened over one part in a thousand
    if (bar > 0.0) c *= smoothstep(bar - 0.0005, bar + 0.0005, min(i.uv.y, 1.0 - i.uv.y));
    c *= 1.0 - fade;                                            // fade to black
    return float4(c, base.a);
}
)";

    constexpr int kSlots = 4;
    constexpr DXGI_FORMAT kSoftFormat = DXGI_FORMAT_R16G16B16A16_FLOAT;     // the shrunk copies: no banding, holds HDR
    constexpr int kSoft = 3;                                     // shrunk textures: quarter size, and two of an eighth to blur between
    constexpr float kHazeSize = 0.018f;                          // one blur's standard deviation, as a part of the picture's height (it is applied twice)

    using PresentFn = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain*, UINT, UINT);
    using Present1Fn = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain1*, UINT, UINT, const DXGI_PRESENT_PARAMETERS*);
    using ExecuteFn = void(STDMETHODCALLTYPE*)(ID3D12CommandQueue*, UINT, ID3D12CommandList* const*);
    PresentFn g_present = nullptr;
    Present1Fn g_present1 = nullptr;
    ExecuteFn g_execute = nullptr;

    LogFn g_log = nullptr;
    bool g_hdr = false;
    std::atomic<float> g_blur{ 0 }, g_flash{ 0 };
    std::atomic<DWORD> g_set_at{ 0 };
    std::atomic<float> g_bar_aspect{ 0 }, g_bar_amount{ 0 };
    std::atomic<DWORD> g_bar_at{ 0 };
    std::atomic<float> g_fade_from{ 0 }, g_fade_to{ 0 }, g_fade_seconds{ 0 };
    std::atomic<DWORD> g_fade_at{ 0 };

    float FadeNow() {
        const DWORD at = g_fade_at.load();
        if (!at) return 0;
        const float since = float(GetTickCount() - at) / 1000, seconds = g_fade_seconds.load();
        if (since > seconds + 2.5f) return 0;                    // finished long ago: 0 stays 0, and black is never left behind
        float t = seconds > 0 ? since / seconds : 1.0f;
        t = t < 0 ? 0 : t > 1 ? 1 : t;
        return g_fade_from.load() + (g_fade_to.load() - g_fade_from.load()) * t * t * (3 - 2 * t);
    }
    std::atomic<unsigned> g_drawn{ 0 }, g_seen{ 0 }, g_wanted{ 0 };
    std::atomic<bool> g_failed{ false };

    // direct queues seen submitting work (the swap chain's own is one of them)
    constexpr int kQueues = 32;
    std::atomic<ID3D12CommandQueue*> g_queues[kQueues] = {};
    thread_local ID3D12CommandQueue* t_last_queue = nullptr;     // the direct queue this thread submitted to last
    // swap chains seen being created, with the queue they were created on
    constexpr int kChains = 16;
    struct Made { std::atomic<IDXGISwapChain*> chain{ nullptr }; std::atomic<ID3D12CommandQueue*> queue{ nullptr }; } g_made[kChains];
    std::atomic<unsigned> g_made_next{ 0 };
    IDXGISwapChain* g_reported[8] = {};                          // chains whose first affected frame has been logged
    IDXGISwapChain* g_unfound = nullptr;

    struct State {
        IDXGISwapChain* chain = nullptr;
        ID3D12CommandQueue* queue = nullptr;
        ID3D12Device* device = nullptr;
        ID3D12CommandAllocator* alloc[kSlots] = {};
        ID3D12GraphicsCommandList* list = nullptr;
        ID3D12Fence* fence = nullptr;
        UINT64 slot_value[kSlots] = {}, value = 0;
        int slot = 0;
        ID3D12RootSignature* root = nullptr;
        ID3D12PipelineState* pso = nullptr;                      // composite
        ID3D12PipelineState* down = nullptr;
        ID3D12PipelineState* gauss = nullptr;
        ID3D12Resource* soft[kSoft] = {};
        ID3D12DescriptorHeap* srv = nullptr;
        ID3D12DescriptorHeap* rtv = nullptr;
        ID3D12Resource* copy = nullptr;
        DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
        UINT width = 0, height = 0;
    } g;
    std::mutex g_lock;

    void Log(const char* fmt, ...) {
        if (!g_log) return;
        char line[400];
        va_list a;
        va_start(a, fmt);
        vsnprintf(line, sizeof(line), fmt, a);
        va_end(a);
        g_log(line);
    }

    template <class T> void Drop(T*& p) { if (p) { p->Release(); p = nullptr; } }

    bool Fail(const char* what, HRESULT hr) {
        if (!g_failed.exchange(true)) Log("screenfx: %s failed (0x%08lx); the effect is off", what, (unsigned long)hr);
        return false;
    }

    // Waits until the GPU has finished everything we sent.
    void Idle() {
        if (!g.fence || g.fence->GetCompletedValue() >= g.value) return;
        const HANDLE done = CreateEventA(nullptr, FALSE, FALSE, nullptr);
        if (done && SUCCEEDED(g.fence->SetEventOnCompletion(g.value, done))) WaitForSingleObject(done, 500);
        if (done) CloseHandle(done);
    }

    void Release() {
        Idle();
        for (auto& a : g.alloc) Drop(a);
        for (auto& t : g.soft) Drop(t);
        Drop(g.list); Drop(g.fence); Drop(g.root); Drop(g.pso); Drop(g.down); Drop(g.gauss); Drop(g.srv); Drop(g.rtv); Drop(g.copy); Drop(g.device);
        g = State{};
    }

    bool Peek(const void* at, void** out) {
        SIZE_T got = 0;
        return ReadProcessMemory(GetCurrentProcess(), at, out, sizeof(*out), &got) && got == sizeof(*out);
    }
    ID3D12CommandQueue* Known(void* v) {
        if (v)
            for (auto& q : g_queues)
                if (q.load() == v) return static_cast<ID3D12CommandQueue*>(v);
        return nullptr;
    }

    // The queue a swap chain presents with: the one it was created on if that was seen; else the one referred to inside the swap chain object (directly, then one
    // pointer away); else the queue the presenting thread submitted to last.
    ID3D12CommandQueue* QueueOf(IDXGISwapChain* chain, const char** how) {
        for (auto& m : g_made)
            if (m.chain.load() == chain && m.queue.load()) { *how = "seen at creation"; return m.queue.load(); }
        const char* base = reinterpret_cast<const char*>(chain);
        for (size_t off = 0; off < 0x800; off += sizeof(void*)) {
            void* v = nullptr;
            if (!Peek(base + off, &v)) break;
            if (ID3D12CommandQueue* q = Known(v)) { *how = "found in the swap chain"; return q; }
        }
        for (size_t off = 0; off < 0x800; off += sizeof(void*)) {
            void* v = nullptr;
            if (!Peek(base + off, &v)) break;
            if (reinterpret_cast<uintptr_t>(v) < 0x10000 || (reinterpret_cast<uintptr_t>(v) & 7)) continue;
            for (size_t in = 0; in < 0x400; in += sizeof(void*)) {
                void* w = nullptr;
                if (!Peek(static_cast<const char*>(v) + in, &w)) break;
                if (ID3D12CommandQueue* q = Known(w)) { *how = "found behind the swap chain"; return q; }
            }
        }
        if (t_last_queue) { *how = "the presenting thread's queue"; return t_last_queue; }
        return nullptr;
    }

    // A swap chain of this process big enough to be the game's picture. Reports the window class once per chain.
    bool Ours(IDXGISwapChain* chain) {
        DXGI_SWAP_CHAIN_DESC d{};
        DWORD pid = 0;
        if (FAILED(chain->GetDesc(&d)) || d.BufferDesc.Width < 640) return false;
        if (d.OutputWindow && (!GetWindowThreadProcessId(d.OutputWindow, &pid) || pid != GetCurrentProcessId())) return false;
        for (auto& seen : g_reported) {
            if (seen == chain) return true;
            if (!seen) {
                seen = chain;
                char name[64] = {};
                if (d.OutputWindow) GetClassNameA(d.OutputWindow, name, sizeof(name));
                Log("screenfx: swap chain %p, window class '%s', %ux%u, format %d", (void*)chain, name, d.BufferDesc.Width, d.BufferDesc.Height, int(d.BufferDesc.Format));
                break;
            }
        }
        return true;
    }

    bool Compile(const char* entry, const char* target, ID3DBlob** out) {
        ID3DBlob* err = nullptr;
        const HRESULT hr = D3DCompile(kShader, std::strlen(kShader), "screenfx", nullptr, nullptr, entry, target, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, out, &err);
        if (FAILED(hr) && err) Log("screenfx: %s", (const char*)err->GetBufferPointer());
        Drop(err);
        return SUCCEEDED(hr) ? true : Fail("shader compile", hr);
    }

    bool CreatePipelines(DXGI_FORMAT format) {
        ID3DBlob *err = nullptr, *sig = nullptr;
        D3D12_DESCRIPTOR_RANGE range{ D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 2, 0, 0, 0 };
        D3D12_ROOT_PARAMETER params[2]{};
        params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[0].DescriptorTable = { 1, &range };
        params[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        params[1].Constants = { 0, 0, 8 };
        params[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        D3D12_STATIC_SAMPLER_DESC sampler{};
        sampler.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
        sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        sampler.ComparisonFunc = D3D12_COMPARISON_FUNC_ALWAYS;
        sampler.MaxLOD = D3D12_FLOAT32_MAX;
        sampler.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        const D3D12_ROOT_SIGNATURE_DESC rs{ 2, params, 1, &sampler, D3D12_ROOT_SIGNATURE_FLAG_NONE };
        // the serialiser from the d3d12.dll the game already has loaded
        const auto serialize = reinterpret_cast<PFN_D3D12_SERIALIZE_ROOT_SIGNATURE>(GetProcAddress(GetModuleHandleA("d3d12.dll"), "D3D12SerializeRootSignature"));
        HRESULT hr = serialize ? serialize(&rs, D3D_ROOT_SIGNATURE_VERSION_1, &sig, &err) : E_FAIL;
        if (SUCCEEDED(hr)) hr = g.device->CreateRootSignature(0, sig->GetBufferPointer(), sig->GetBufferSize(), IID_PPV_ARGS(&g.root));
        Drop(err); Drop(sig);
        if (FAILED(hr)) return Fail("root signature", hr);

        ID3DBlob* vs = nullptr;
        if (!Compile("vs", "vs_5_0", &vs)) return false;
        const struct { const char* entry; DXGI_FORMAT format; ID3D12PipelineState** out; } passes[] = {
            { "down", kSoftFormat, &g.down }, { "gauss", kSoftFormat, &g.gauss }, { "ps", format, &g.pso } };
        for (const auto& pass : passes) {
            ID3DBlob* ps = nullptr;
            if (!Compile(pass.entry, "ps_5_0", &ps)) { Drop(vs); return false; }
            D3D12_GRAPHICS_PIPELINE_STATE_DESC d{};
            d.pRootSignature = g.root;
            d.VS = { vs->GetBufferPointer(), vs->GetBufferSize() };
            d.PS = { ps->GetBufferPointer(), ps->GetBufferSize() };
            d.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
            d.SampleMask = UINT_MAX;
            d.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
            d.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
            d.RasterizerState.DepthClipEnable = TRUE;
            d.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
            d.NumRenderTargets = 1;
            d.RTVFormats[0] = pass.format;
            d.SampleDesc.Count = 1;
            hr = g.device->CreateGraphicsPipelineState(&d, IID_PPV_ARGS(pass.out));
            Drop(ps);
            if (FAILED(hr)) { Drop(vs); return Fail("pipeline", hr); }
        }
        Drop(vs);
        return true;
    }

    // Texture sizes: soft[0] a quarter of the picture, soft[1] and soft[2] an eighth.
    UINT SoftWidth(int n) { const UINT w = g.width / (n == 0 ? 4 : 8); return w ? w : 1; }
    UINT SoftHeight(int n) { const UINT h = g.height / (n == 0 ? 4 : 8); return h ? h : 1; }

    // Descriptors: render targets 0 = the back buffer, 1.. = the soft textures. Shader tables are pairs (t0, t1), one pair per kind of pass.
    enum Table { kFromCopy, kFromQuarter, kFromSoft1, kFromSoft2, kComposite, kTables };

    D3D12_CPU_DESCRIPTOR_HANDLE Target(int n) {
        D3D12_CPU_DESCRIPTOR_HANDLE h = g.rtv->GetCPUDescriptorHandleForHeapStart();
        h.ptr += SIZE_T(n) * g.device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
        return h;
    }
    void View(ID3D12Resource* r, DXGI_FORMAT format, int at) {
        D3D12_SHADER_RESOURCE_VIEW_DESC s{};
        s.Format = format;
        s.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        s.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        s.Texture2D.MipLevels = 1;
        D3D12_CPU_DESCRIPTOR_HANDLE h = g.srv->GetCPUDescriptorHandleForHeapStart();
        h.ptr += SIZE_T(at) * g.device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        g.device->CreateShaderResourceView(r, &s, h);
    }

    bool Prepare(IDXGISwapChain* chain, const D3D12_RESOURCE_DESC& back) {
        if (g.chain == chain && g.format == back.Format && g.width == back.Width && g.height == back.Height) return true;
        const char* how = "";
        ID3D12CommandQueue* queue = QueueOf(chain, &how);
        if (!queue) {                                        // not seen submitting yet: try again next frame
            if (g_unfound != chain) { g_unfound = chain; Log("screenfx: no queue found yet for swap chain %p", (void*)chain); }
            return false;
        }
        Release();
        HRESULT hr = chain->GetDevice(IID_PPV_ARGS(&g.device));
        if (FAILED(hr)) return Fail("device", hr);
        for (auto& a : g.alloc)
            if (FAILED(hr = g.device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&a)))) return Fail("allocator", hr);
        if (FAILED(hr = g.device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, g.alloc[0], nullptr, IID_PPV_ARGS(&g.list)))) return Fail("command list", hr);
        g.list->Close();
        if (FAILED(hr = g.device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&g.fence)))) return Fail("fence", hr);
        D3D12_DESCRIPTOR_HEAP_DESC h{ D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, kTables * 2, D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE, 0 };
        if (FAILED(hr = g.device->CreateDescriptorHeap(&h, IID_PPV_ARGS(&g.srv)))) return Fail("srv heap", hr);
        h = { D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 1 + kSoft, D3D12_DESCRIPTOR_HEAP_FLAG_NONE, 0 };
        if (FAILED(hr = g.device->CreateDescriptorHeap(&h, IID_PPV_ARGS(&g.rtv)))) return Fail("rtv heap", hr);

        D3D12_HEAP_PROPERTIES heap{ D3D12_HEAP_TYPE_DEFAULT };
        D3D12_RESOURCE_DESC t = back;
        t.Flags = D3D12_RESOURCE_FLAG_NONE;
        if (FAILED(hr = g.device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &t, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&g.copy))))
            return Fail("frame copy", hr);
        g.width = UINT(back.Width);
        g.height = back.Height;
        for (int n = 0; n < kSoft; ++n) {
            D3D12_RESOURCE_DESC d{};
            d.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
            d.Width = SoftWidth(n); d.Height = SoftHeight(n); d.DepthOrArraySize = 1; d.MipLevels = 1;
            d.Format = kSoftFormat; d.SampleDesc.Count = 1; d.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
            if (FAILED(hr = g.device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &d, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, nullptr, IID_PPV_ARGS(&g.soft[n]))))
                return Fail("soft texture", hr);
            g.device->CreateRenderTargetView(g.soft[n], nullptr, Target(1 + n));
        }
        for (const int table : { kFromCopy, kComposite }) View(g.copy, back.Format, table * 2);
        View(g.copy, back.Format, kFromCopy * 2 + 1);
        for (int n = 0; n < kSoft; ++n)
            for (int slot = 0; slot < 2; ++slot) View(g.soft[n], kSoftFormat, (kFromQuarter + n) * 2 + slot);
        View(g.soft[1], kSoftFormat, kComposite * 2 + 1);
        if (!CreatePipelines(back.Format)) return false;
        g.chain = chain;
        g.queue = queue;
        g.format = back.Format;
        Log("screenfx: drawing on %ux%u, format %d, queue %s", g.width, g.height, int(g.format), how);
        return true;
    }

    void Barrier(ID3D12Resource* r, D3D12_RESOURCE_STATES from, D3D12_RESOURCE_STATES to) {
        D3D12_RESOURCE_BARRIER b{};
        b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        b.Transition = { r, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, from, to };
        g.list->ResourceBarrier(1, &b);
    }

    void Draw(IDXGISwapChain* chain, float blur, float flash, float bar_aspect, float bar_amount, float fade) {
        IDXGISwapChain3* chain3 = nullptr;
        if (FAILED(chain->QueryInterface(IID_PPV_ARGS(&chain3)))) return;
        const UINT index = chain3->GetCurrentBackBufferIndex();
        chain3->Release();
        ID3D12Resource* back = nullptr;
        if (FAILED(chain->GetBuffer(index, IID_PPV_ARGS(&back)))) return;      // not a D3D12 swap chain
        const D3D12_RESOURCE_DESC desc = back->GetDesc();
        if (desc.SampleDesc.Count != 1 || !Prepare(chain, desc)) { back->Release(); return; }

        const int slot = g.slot;
        if (g.fence->GetCompletedValue() < g.slot_value[slot]) { back->Release(); return; }   // the GPU is behind: skip this frame rather than wait
        if (FAILED(g.alloc[slot]->Reset()) || FAILED(g.list->Reset(g.alloc[slot], nullptr))) { back->Release(); Fail("reset", E_FAIL); return; }

        Barrier(back, D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_COPY_SOURCE);
        g.list->CopyResource(g.copy, back);
        Barrier(back, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
        Barrier(g.copy, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);

        g.device->CreateRenderTargetView(back, nullptr, Target(0));
        const float aspect = float(g.width) / float(g.height ? g.height : 1);
        const float kind = g.format == DXGI_FORMAT_R16G16B16A16_FLOAT ? 2.0f : g.format == DXGI_FORMAT_R10G10B10A2_UNORM && g_hdr ? 1.0f : 0.0f;
        g.list->SetGraphicsRootSignature(g.root);
        g.list->SetDescriptorHeaps(1, &g.srv);
        g.list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        const UINT step = g.device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        // one full-screen triangle with `pso`, reading the textures of `table`, into render target `target` of the given size
        auto pass = [&](ID3D12PipelineState* pso, int table, int target, UINT width, UINT height, float stride_x, float stride_y) {
            // each bar: half of what has to go from the height to reach the wanted shape (nothing on a picture already that wide)
            const float bar = bar_aspect > 0 && aspect < bar_aspect ? (1 - aspect / bar_aspect) * 0.5f * bar_amount : 0.0f;
            const float constants[8] = { blur, flash, aspect, kind, stride_x, stride_y, bar, fade };
            const D3D12_VIEWPORT viewport{ 0, 0, float(width), float(height), 0, 1 };
            const D3D12_RECT scissor{ 0, 0, LONG(width), LONG(height) };
            const D3D12_CPU_DESCRIPTOR_HANDLE to = Target(target);
            D3D12_GPU_DESCRIPTOR_HANDLE from = g.srv->GetGPUDescriptorHandleForHeapStart();
            from.ptr += UINT64(table) * 2 * step;
            g.list->SetPipelineState(pso);
            g.list->SetGraphicsRootDescriptorTable(0, from);
            g.list->SetGraphicsRoot32BitConstants(1, 8, constants, 0);
            g.list->RSSetViewports(1, &viewport);
            g.list->RSSetScissorRects(1, &scissor);
            g.list->OMSetRenderTargets(1, &to, FALSE, nullptr);
            g.list->DrawInstanced(3, 1, 0, 0);
        };
        auto soften = [&](ID3D12PipelineState* pso, int table, int n, float stride_x, float stride_y) {
            Barrier(g.soft[n], D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
            pass(pso, table, 1 + n, SoftWidth(n), SoftHeight(n), stride_x, stride_y);
            Barrier(g.soft[n], D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        };
        if (blur > 0 || flash > 0) {                                                   // bars alone need no haze
            soften(g.down, kFromCopy, 0, 1.0f / g.width, 1.0f / g.height);                 // to a quarter
            soften(g.down, kFromQuarter, 1, 1.0f / SoftWidth(0), 1.0f / SoftHeight(0));    // to an eighth
            const float third = kHazeSize * SoftHeight(1) / 3.0f;                          // in eighth-size texels
            for (int twice = 0; twice < 2; ++twice) {
                soften(g.gauss, kFromSoft1, 2, third / SoftWidth(1), 0);
                soften(g.gauss, kFromSoft2, 1, 0, third / SoftHeight(1));
            }
        }
        pass(g.pso, kComposite, 0, g.width, g.height, 0, 0);

        Barrier(back, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PRESENT);
        Barrier(g.copy, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_DEST);
        const HRESULT hr = g.list->Close();
        back->Release();                                     // no reference to the swap chain's buffers is held between frames (it may be resized)
        if (FAILED(hr)) { Fail("record", hr); return; }
        ID3D12CommandList* lists[] = { g.list };
        g_execute(g.queue, 1, lists);
        g.queue->Signal(g.fence, ++g.value);
        g.slot_value[slot] = g.value;
        g.slot = (slot + 1) % kSlots;
        if (g_drawn.fetch_add(1) == 0) Log("screenfx: first frame drawn");
    }

    bool Guarded(IDXGISwapChain* chain, float blur, float flash, float bar_aspect, float bar_amount, float fade) {
        __try { Draw(chain, blur, flash, bar_aspect, bar_amount, fade); return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    }

    void OnPresent(IDXGISwapChain* chain, UINT flags) {
        ++g_seen;
        if (g_failed.load() || (flags & DXGI_PRESENT_TEST)) return;
        const DWORD now = GetTickCount();
        const bool hazed = now - g_set_at.load() <= 250, barred = now - g_bar_at.load() <= 250;
        const float blur = hazed ? g_blur.load() : 0, flash = hazed ? g_flash.load() : 0;
        const float bar_aspect = barred ? g_bar_aspect.load() : 0, bar_amount = barred ? g_bar_amount.load() : 0;
        const float fade = FadeNow();
        if (blur < 0.004f && flash < 0.004f && fade < 0.004f && !(bar_aspect > 0 && bar_amount > 0.001f)) return;
        ++g_wanted;
        std::unique_lock<std::mutex> guard(g_lock, std::try_to_lock);
        if (!guard.owns_lock() || !Ours(chain)) return;
        if (!Guarded(chain, blur, flash, bar_aspect, bar_amount, fade)) { g_failed = true; Log("screenfx: crashed while drawing; the effect is off"); }
    }

    HRESULT STDMETHODCALLTYPE PresentHook(IDXGISwapChain* chain, UINT sync, UINT flags) {
        OnPresent(chain, flags);
        return g_present(chain, sync, flags);
    }
    HRESULT STDMETHODCALLTYPE Present1Hook(IDXGISwapChain1* chain, UINT sync, UINT flags, const DXGI_PRESENT_PARAMETERS* p) {
        OnPresent(chain, flags);
        return g_present1(chain, sync, flags, p);
    }
    void STDMETHODCALLTYPE ExecuteHook(ID3D12CommandQueue* queue, UINT count, ID3D12CommandList* const* lists) {
        bool known = false;
        for (auto& q : g_queues) if (q.load(std::memory_order_relaxed) == queue) { known = true; break; }
        if (!known && queue->GetDesc().Type == D3D12_COMMAND_LIST_TYPE_DIRECT) {
            for (auto& q : g_queues) { ID3D12CommandQueue* none = nullptr; if (q.compare_exchange_strong(none, queue)) break; }
            known = true;
        }
        if (known) t_last_queue = queue;
        g_execute(queue, count, lists);
    }

    // Remember the queue a new swap chain was created on (for Direct3D 12 the "device" argument is the command queue).
    void Remember(IUnknown* device, IUnknown* made) {
        ID3D12CommandQueue* queue = nullptr;
        IDXGISwapChain* chain = nullptr;
        if (!device || !made || FAILED(device->QueryInterface(IID_PPV_ARGS(&queue)))) return;
        if (SUCCEEDED(made->QueryInterface(IID_PPV_ARGS(&chain)))) {
            Made* slot = nullptr;
            for (auto& m : g_made) if (m.chain.load() == chain) slot = &m;
            if (!slot) slot = &g_made[g_made_next++ % kChains];
            slot->queue = queue;
            slot->chain = chain;
            chain->Release();
        }
        queue->Release();
    }
    using CreateFn = HRESULT(STDMETHODCALLTYPE*)(IDXGIFactory*, IUnknown*, DXGI_SWAP_CHAIN_DESC*, IDXGISwapChain**);
    using CreateHwndFn = HRESULT(STDMETHODCALLTYPE*)(IDXGIFactory2*, IUnknown*, HWND, const DXGI_SWAP_CHAIN_DESC1*, const DXGI_SWAP_CHAIN_FULLSCREEN_DESC*, IDXGIOutput*, IDXGISwapChain1**);
    CreateFn g_create = nullptr;
    CreateHwndFn g_create_hwnd = nullptr;
    HRESULT STDMETHODCALLTYPE CreateHook_(IDXGIFactory* f, IUnknown* device, DXGI_SWAP_CHAIN_DESC* d, IDXGISwapChain** out) {
        const HRESULT hr = g_create(f, device, d, out);
        if (SUCCEEDED(hr) && out) Remember(device, *out);
        return hr;
    }
    HRESULT STDMETHODCALLTYPE CreateHwndHook(IDXGIFactory2* f, IUnknown* device, HWND w, const DXGI_SWAP_CHAIN_DESC1* d, const DXGI_SWAP_CHAIN_FULLSCREEN_DESC* fs,
                                             IDXGIOutput* o, IDXGISwapChain1** out) {
        const HRESULT hr = g_create_hwnd(f, device, w, d, fs, o, out);
        if (SUCCEEDED(hr) && out) Remember(device, *out);
        return hr;
    }

    bool Hook(void* target, void* detour, void** original) { return MH_CreateHook(target, detour, original) == MH_OK && MH_EnableHook(target) == MH_OK; }
}

    bool Install(bool hdr, LogFn log) {
        static std::mutex once;
        static int result = -1;
        std::lock_guard<std::mutex> guard(once);
        if (result >= 0) return result == 1;
        result = 0;
        g_log = log;
        g_hdr = hdr;

        // A throwaway device, queue and swap chain on a hidden window, only to read where the three functions live.
        const HMODULE d3d12 = LoadLibraryA("d3d12.dll"), dxgi = LoadLibraryA("dxgi.dll");
        if (!d3d12 || !dxgi) { Log("screenfx: no d3d12 / dxgi"); return false; }
        const auto create_device = reinterpret_cast<PFN_D3D12_CREATE_DEVICE>(GetProcAddress(d3d12, "D3D12CreateDevice"));
        using FactoryFn = HRESULT(WINAPI*)(REFIID, void**);
        const auto create_factory = reinterpret_cast<FactoryFn>(GetProcAddress(dxgi, "CreateDXGIFactory1"));
        IDXGIFactory4* factory = nullptr;
        ID3D12Device* device = nullptr;
        ID3D12CommandQueue* queue = nullptr;
        IDXGISwapChain1* chain = nullptr;
        HWND window = CreateWindowExA(0, "STATIC", "screenfx probe", WS_POPUP, 0, 0, 16, 16, nullptr, nullptr, GetModuleHandleA(nullptr), nullptr);
        HRESULT hr = create_device && create_factory && window ? S_OK : E_FAIL;
        if (SUCCEEDED(hr)) hr = create_factory(IID_PPV_ARGS(&factory));
        if (SUCCEEDED(hr)) hr = create_device(nullptr, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device));
        D3D12_COMMAND_QUEUE_DESC q{};
        if (SUCCEEDED(hr)) hr = device->CreateCommandQueue(&q, IID_PPV_ARGS(&queue));
        DXGI_SWAP_CHAIN_DESC1 s{};
        s.Width = s.Height = 16;
        s.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        s.SampleDesc.Count = 1;
        s.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        s.BufferCount = 2;
        s.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
        if (SUCCEEDED(hr)) hr = factory->CreateSwapChainForHwnd(queue, window, &s, nullptr, nullptr, &chain);
        void *present = nullptr, *present1 = nullptr, *execute = nullptr, *create = nullptr, *create_hwnd = nullptr;
        if (SUCCEEDED(hr)) {
            void** factory_table = *reinterpret_cast<void***>(factory);
            create = factory_table[10];
            create_hwnd = factory_table[15];
            void** chain_table = *reinterpret_cast<void***>(chain);
            void** queue_table = *reinterpret_cast<void***>(queue);
            present = chain_table[8];
            present1 = chain_table[22];
            execute = queue_table[10];
        }
        Drop(chain); Drop(queue); Drop(device); Drop(factory);
        if (window) DestroyWindow(window);
        if (!present) { Log("screenfx: could not make the probe swap chain (0x%08lx)", (unsigned long)hr); return false; }
        const MH_STATUS init = MH_Initialize();
        const bool ok = (init == MH_OK || init == MH_ERROR_ALREADY_INITIALIZED)
            && Hook(execute, reinterpret_cast<void*>(&ExecuteHook), reinterpret_cast<void**>(&g_execute))
            && Hook(present, reinterpret_cast<void*>(&PresentHook), reinterpret_cast<void**>(&g_present))
            && Hook(present1, reinterpret_cast<void*>(&Present1Hook), reinterpret_cast<void**>(&g_present1));
        if (ok && !(Hook(create, reinterpret_cast<void*>(&CreateHook_), reinterpret_cast<void**>(&g_create))
                    && Hook(create_hwnd, reinterpret_cast<void*>(&CreateHwndHook), reinterpret_cast<void**>(&g_create_hwnd))))
            Log("screenfx: swap chain creation not hooked (the queue will be searched for instead)");
        Log(ok ? "screenfx: ready" : "screenfx: could not hook the swap chain");
        result = ok ? 1 : 0;
        return ok;
    }

    void Set(float blur, float flash) {
        g_blur = blur;
        g_flash = flash;
        g_set_at = GetTickCount();
    }
    void SetBars(float aspect, float amount) {
        g_bar_aspect = aspect;
        g_bar_amount = amount;
        g_bar_at = GetTickCount();
    }
    void Fade(float target, float seconds) {
        const float from = FadeNow();
        g_fade_from = from;
        g_fade_to = target;
        g_fade_seconds = seconds;
        g_fade_at = GetTickCount() | 1;
    }
    unsigned FramesDrawn() { return g_drawn.load(); }
    unsigned PresentsSeen() { return g_seen.load(); }
    unsigned PresentsWanted() { return g_wanted.load(); }
    bool Failed() { return g_failed.load(); }
}
