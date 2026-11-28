// Offline check of the screen effect (no game): a window with a real swap chain shows a picture, screenfx hooks it, and the presented frame is read back.
//   fx_test.exe <in.rgba 1280x720> <out dir>     writes <out dir>\fx_<n>.rgba; exit code 0 = all checks passed
#include "../src/screenfx.h"

#include <Windows.h>
#include <d3d12.h>
#include <dxgi1_6.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

static int g_fail = 0;
#define CHECK(c, ...) do { if (!(c)) { ++g_fail; printf("FAIL: " __VA_ARGS__); printf("\n"); } } while (0)
#define MUST(x) do { const HRESULT hr_ = (x); if (FAILED(hr_)) { printf("FAIL line %d: 0x%08lx\n", __LINE__, (unsigned long)hr_); exit(1); } } while (0)

static ID3D12Device* dev;
static ID3D12CommandQueue* queue;
static IDXGISwapChain3* chain;
static ID3D12CommandAllocator* alloc;
static ID3D12GraphicsCommandList* list;
static ID3D12Fence* fence;
static UINT64 value;

static void Wait() {
    MUST(queue->Signal(fence, ++value));
    while (fence->GetCompletedValue() < value) Sleep(1);
}
static void Barrier(ID3D12Resource* r, D3D12_RESOURCE_STATES a, D3D12_RESOURCE_STATES b) {
    D3D12_RESOURCE_BARRIER x{};
    x.Transition = { r, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, a, b };
    list->ResourceBarrier(1, &x);
}
static ID3D12Resource* Buffer(UINT64 size, D3D12_HEAP_TYPE type, D3D12_RESOURCE_STATES state) {
    D3D12_HEAP_PROPERTIES h{ type };
    D3D12_RESOURCE_DESC d{};
    d.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    d.Width = size; d.Height = 1; d.DepthOrArraySize = 1; d.MipLevels = 1; d.SampleDesc.Count = 1; d.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    ID3D12Resource* r = nullptr;
    MUST(dev->CreateCommittedResource(&h, D3D12_HEAP_FLAG_NONE, &d, state, nullptr, IID_PPV_ARGS(&r)));
    return r;
}

// Shows `pixels`, with the effect at (blur, flash), and returns what was presented.
static std::vector<unsigned char> Frame(const std::vector<unsigned char>& pixels, float blur, float flash) {
    const UINT index = chain->GetCurrentBackBufferIndex();
    ID3D12Resource* back = nullptr;
    MUST(chain->GetBuffer(index, IID_PPV_ARGS(&back)));
    const D3D12_RESOURCE_DESC desc = back->GetDesc();
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT fp{};
    UINT64 size = 0;
    dev->GetCopyableFootprints(&desc, 0, 1, 0, &fp, nullptr, nullptr, &size);
    const UINT w = UINT(desc.Width), h = desc.Height;
    ID3D12Resource* up = Buffer(size, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ);
    unsigned char* map = nullptr;
    MUST(up->Map(0, nullptr, (void**)&map));
    for (UINT y = 0; y < h; ++y) std::memcpy(map + y * fp.Footprint.RowPitch, pixels.data() + size_t(y % 720) * 1280 * 4, size_t(w < 1280 ? w : 1280) * 4);
    up->Unmap(0, nullptr);
    MUST(alloc->Reset());
    MUST(list->Reset(alloc, nullptr));
    Barrier(back, D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_COPY_DEST);
    D3D12_TEXTURE_COPY_LOCATION to{ back, D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX }, from{ up, D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT };
    from.PlacedFootprint = fp;
    list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
    Barrier(back, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PRESENT);
    MUST(list->Close());
    ID3D12CommandList* lists[] = { list };
    queue->ExecuteCommandLists(1, lists);
    Wait();

    screenfx::Set(blur, flash);
    MUST(chain->Present(0, 0));
    Wait();

    ID3D12Resource* read = Buffer(size, D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_STATE_COPY_DEST);
    MUST(alloc->Reset());
    MUST(list->Reset(alloc, nullptr));
    Barrier(back, D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_COPY_SOURCE);
    D3D12_TEXTURE_COPY_LOCATION src{ back, D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX }, dst{ read, D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT };
    dst.PlacedFootprint = fp;
    list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
    Barrier(back, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_PRESENT);
    MUST(list->Close());
    queue->ExecuteCommandLists(1, lists);
    Wait();
    std::vector<unsigned char> out(size_t(w) * h * 4);
    MUST(read->Map(0, nullptr, (void**)&map));
    for (UINT y = 0; y < h; ++y) std::memcpy(out.data() + size_t(y) * w * 4, map + y * fp.Footprint.RowPitch, size_t(w) * 4);
    read->Unmap(0, nullptr);
    up->Release(); read->Release(); back->Release();
    return out;
}

// Mean absolute difference over a rectangle given as fractions of the frame.
static double Diff(const std::vector<unsigned char>& a, const std::vector<unsigned char>& b, double x0, double y0, double x1, double y1, int w = 1280, int h = 720) {
    double sum = 0;
    long n = 0;
    for (int y = int(y0 * h); y < int(y1 * h); ++y)
        for (int x = int(x0 * w); x < int(x1 * w); ++x)
            for (int c = 0; c < 3; ++c, ++n) sum += std::abs(int(a[(size_t(y) * w + x) * 4 + c]) - int(b[(size_t(y) * w + x) * 4 + c]));
    return sum / n;
}
static double Mean(const std::vector<unsigned char>& a) {
    double sum = 0;
    for (size_t i = 0; i < a.size(); i += 4) sum += a[i] + a[i + 1] + a[i + 2];
    return sum / (a.size() / 4 * 3);
}

int main(int argc, char** argv) {
    if (argc < 3) return 2;
    std::vector<unsigned char> source(1280 * 720 * 4);
    FILE* f = nullptr;
    fopen_s(&f, argv[1], "rb");
    if (!f || fread(source.data(), 1, source.size(), f) != source.size()) { printf("cannot read the picture\n"); return 2; }
    fclose(f);

    WNDCLASSA wc{};
    wc.lpfnWndProc = DefWindowProcA; wc.hInstance = GetModuleHandleA(nullptr); wc.lpszClassName = "FxTest";
    RegisterClassA(&wc);
    HWND window = CreateWindowA("FxTest", "fx test", WS_POPUP, 0, 0, 1280, 720, nullptr, nullptr, wc.hInstance, nullptr);
    IDXGIFactory4* factory = nullptr;
    MUST(CreateDXGIFactory1(IID_PPV_ARGS(&factory)));
    MUST(D3D12CreateDevice(nullptr, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&dev)));
    D3D12_COMMAND_QUEUE_DESC q{};
    ID3D12CommandQueue* other = nullptr;                      // a second direct queue the swap chain does not use: must not be picked
    MUST(dev->CreateCommandQueue(&q, IID_PPV_ARGS(&other)));
    MUST(dev->CreateCommandQueue(&q, IID_PPV_ARGS(&queue)));
    DXGI_SWAP_CHAIN_DESC1 s{};
    s.Width = 1280; s.Height = 720; s.Format = DXGI_FORMAT_R8G8B8A8_UNORM; s.SampleDesc.Count = 1;
    s.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT; s.BufferCount = 3; s.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
    IDXGISwapChain1* first = nullptr;
    MUST(factory->CreateSwapChainForHwnd(queue, window, &s, nullptr, nullptr, &first));
    MUST(first->QueryInterface(IID_PPV_ARGS(&chain)));
    first->Release();
    MUST(dev->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&alloc)));
    MUST(dev->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, alloc, nullptr, IID_PPV_ARGS(&list)));
    list->Close();
    MUST(dev->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence)));

    CHECK(screenfx::Install(false, [](const char* line) { printf("  %s\n", line); }), "install");
    {   // the other queue submits too
        MUST(alloc->Reset()); MUST(list->Reset(alloc, nullptr)); MUST(list->Close());
        ID3D12CommandList* lists[] = { list };
        other->ExecuteCommandLists(1, lists);
        MUST(other->Signal(fence, ++value));
        while (fence->GetCompletedValue() < value) Sleep(1);
    }

    const float cases[][2] = { { 0, 0 }, { 0.4f, 0 }, { 1, 0 }, { 1, 1 }, { 0.5f, 0.5f } };
    std::vector<std::vector<unsigned char>> out;
    for (int i = 0; i < 5; ++i) {
        out.push_back(Frame(source, cases[i][0], cases[i][1]));
        const std::string path = std::string(argv[2]) + "\\fx_" + std::to_string(i) + ".rgba";
        FILE* o = nullptr;
        fopen_s(&o, path.c_str(), "wb");
        if (o) { fwrite(out.back().data(), 1, out.back().size(), o); fclose(o); }
    }
    CHECK(out[0] == source, "effect at zero changed the frame");
    CHECK(Diff(out[2], source, 0.48, 0.47, 0.52, 0.53) < 0.5, "centre not sharp: %f", Diff(out[2], source, 0.48, 0.47, 0.52, 0.53));
    CHECK(Diff(out[2], source, 0.02, 0.02, 0.20, 0.30) > Diff(out[1], source, 0.02, 0.02, 0.20, 0.30), "stronger blur does not change the corner more");
    CHECK(Diff(out[1], source, 0.02, 0.02, 0.20, 0.30) > 1.0, "corner not blurred");
    CHECK(Mean(out[3]) > Mean(source) + 30, "flash does not brighten: %f vs %f", Mean(out[3]), Mean(source));
    for (int i = 0; i < 40; ++i) Frame(source, 0.6f, 0.2f);     // many frames: the command allocators cycle
    // stale strengths are ignored
    screenfx::Set(1, 1);
    Sleep(400);
    const unsigned before = screenfx::FramesDrawn();
    MUST(chain->Present(0, 0));
    Wait();
    CHECK(screenfx::FramesDrawn() == before, "drew with stale strengths");
    {   // letterbox bars alone: black above and below (0.128 of the height each for 2.39:1 on 16:9), the picture between them untouched
        screenfx::SetBars(2.39f, 1.0f);
        const auto barred = Frame(source, 0, 0);
        const std::vector<unsigned char> black(source.size(), 0);
        CHECK(Diff(barred, black, 0, 0, 1, 0.12) < 0.5 && Diff(barred, black, 0, 0.88, 1, 1) < 0.5, "bars not black");
        CHECK(Diff(barred, source, 0, 0.135, 1, 0.865) < 0.5, "bars changed the picture: %f", Diff(barred, source, 0, 0.135, 1, 0.865));
        screenfx::SetBars(2.39f, 0.5f);
        const auto half = Frame(source, 0, 0);
        CHECK(Diff(half, black, 0, 0, 1, 0.06) < 0.5 && Diff(half, source, 0, 0.07, 1, 0.93) < 0.5, "half-way bars wrong");
        screenfx::SetBars(1.5f, 1.0f);                           // narrower than the picture: nothing to cut
        CHECK(Diff(Frame(source, 0, 0), source, 0, 0, 1, 1) < 0.5, "bars on a narrower shape");
        Sleep(400);
        CHECK(Frame(source, 0, 0) == source, "stale bars still drawn");
    }
    {   // the fade: black when told, half way in between, the picture back afterwards, and never left black
        screenfx::Fade(1, 0);
        const std::vector<unsigned char> black(source.size(), 0);
        CHECK(Diff(Frame(source, 0, 0), black, 0, 0, 1, 1) < 0.5, "fade not black");
        screenfx::Fade(0, 1.0f);
        Sleep(450);
        const double mid = Mean(Frame(source, 0, 0));
        CHECK(mid > Mean(source) * 0.15 && mid < Mean(source) * 0.85, "fade not half way: %f of %f", mid, Mean(source));
        Sleep(900);
        CHECK(Frame(source, 0, 0) == source, "still faded");
        screenfx::Fade(1, 0.1f);
        Sleep(2900);
        CHECK(Frame(source, 0, 0) == source, "black left behind");
    }
    // resize: the effect must hold no reference to the old buffers, and rebuild for the new size
    const HRESULT resized = chain->ResizeBuffers(3, 960, 540, DXGI_FORMAT_R8G8B8A8_UNORM, 0);
    CHECK(SUCCEEDED(resized), "resize failed 0x%08lx", (unsigned long)resized);
    if (SUCCEEDED(resized)) {
        const auto resized_frame = Frame(source, 1, 0.5f);
        CHECK(Mean(resized_frame) > 0, "empty after resize");
    }
    {   // a swap chain made after the hooks: its queue is known from its creation
        HWND second_window = CreateWindowA("FxTest", "fx test 2", WS_POPUP, 0, 0, 1280, 720, nullptr, nullptr, wc.hInstance, nullptr);
        IDXGISwapChain1* made = nullptr;
        MUST(factory->CreateSwapChainForHwnd(queue, second_window, &s, nullptr, nullptr, &made));
        IDXGISwapChain3* old = chain;
        MUST(made->QueryInterface(IID_PPV_ARGS(&chain)));
        made->Release();
        const unsigned before_second = screenfx::FramesDrawn();
        const auto second = Frame(source, 1, 0);
        CHECK(screenfx::FramesDrawn() == before_second + 1, "no draw on a chain made after the hooks");
        CHECK(Diff(second, source, 0.02, 0.02, 0.20, 0.30) > 1.0, "second chain not blurred");
        chain->Release();
        chain = old;
    }
    // 10-bit buffers take the other brightening curve and their own pipeline
    const HRESULT ten = chain->ResizeBuffers(3, 1280, 720, DXGI_FORMAT_R10G10B10A2_UNORM, 0);
    CHECK(SUCCEEDED(ten), "10-bit resize failed");
    const unsigned drawn = screenfx::FramesDrawn();
    if (SUCCEEDED(ten)) Frame(source, 1, 1);
    CHECK(screenfx::FramesDrawn() == drawn + 1, "no draw on 10-bit");
    CHECK(!screenfx::Failed(), "the effect reported a failure");
    CHECK(dev->GetDeviceRemovedReason() == S_OK, "device removed");
    printf("%u frames drawn, %d failures\n", screenfx::FramesDrawn(), g_fail);
    return g_fail ? 1 : 0;
}
