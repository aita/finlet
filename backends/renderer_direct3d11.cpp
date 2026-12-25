// The Direct3D 11 renderer.
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <d3d11.h>
#include <d3dcompiler.h>
#include <dxgi1_4.h>
#include <windows.h>

#include <cstddef>
#include <cstring>
#include <iterator>

#include "renderer_common.hpp"

namespace finlet::render {

namespace {

template <class T>
class Com {
public:
    Com() = default;
    Com(const Com &) = delete;
    Com &operator=(const Com &) = delete;
    Com(Com &&o) noexcept : p_(o.p_) { o.p_ = nullptr; }
    Com &operator=(Com &&o) noexcept {
        std::swap(p_, o.p_);
        return *this;
    }
    ~Com() { reset(); }
    void reset() {
        if (p_) p_->Release();
        p_ = nullptr;
    }
    T *get() const noexcept { return p_; }
    T *operator->() const noexcept { return p_; }
    explicit operator bool() const noexcept { return p_ != nullptr; }
    T **put() {
        reset();
        return &p_;
    }
    T *const *address() const noexcept { return &p_; }

private:
    T *p_ = nullptr;
};

constexpr char shaders[] = R"(
cbuffer Window : register(b0) { float2 scale; float2 unused; };
struct Pixel { float4 position : SV_POSITION; float2 uv : TEXCOORD0; float4 color : COLOR0; };
Pixel vertex(float2 position : POSITION, float2 uv : TEXCOORD0, float4 color : COLOR0) {
    Pixel p;
    p.position = float4(position.x * scale.x - 1.0, 1.0 - position.y * scale.y, 0.0, 1.0);
    p.uv = uv;
    p.color = color;
    return p;
}
Texture2D image : register(t0);
SamplerState filter : register(s0);
float4 colors(Pixel p) : SV_TARGET { return p.color * image.Sample(filter, p.uv); }
float4 coverage(Pixel p) : SV_TARGET { return p.color * image.Sample(filter, p.uv).rrrr; }
)";

class Direct3d11 final : public WindowRenderer {
public:
    explicit Direct3d11(WindowSystem &system) : system_(system) {}
    bool start();

    RendererKind kind() const noexcept override { return RendererKind::direct3d11; }
    const char *device_name() const noexcept override { return name_; }
    void render(const Frame &frame) override;
    void forget_window(WindowId window) override;
    bool lost() const noexcept override { return lost_; }
    bool capture(WindowId window, Vector<std::uint8_t> &pixels, std::uint32_t &width, std::uint32_t &height) override;
    void *native_device() const noexcept override { return device_.get(); }

private:
    struct Texture {
        Com<ID3D11Texture2D> texture;
        Com<ID3D11ShaderResourceView> view;
        TextureFormat format = TextureFormat::rgba8;
        TextureFilter filter = TextureFilter::linear;
        std::uint32_t width = 0, height = 0;
    };
    struct Target {
        Com<IDXGISwapChain1> chain;
        Com<ID3D11Texture2D> color;          // 4 samples a pixel
        Com<ID3D11RenderTargetView> view;
        std::uint32_t width = 0, height = 0;
        bool drawn = false;
    };

    Target *target(WindowId window, WindowSystem::Pixels size);
    bool upload(ID3D11Buffer *buffer, const DrawData &d, bool vertices);
    bool room(Com<ID3D11Buffer> &buffer, std::size_t &size, std::size_t need, UINT bind);
    void apply(const TextureRequest &r);
    void draw(const DrawData &d);
    void check(HRESULT r) {
        if (r == DXGI_ERROR_DEVICE_REMOVED || r == DXGI_ERROR_DEVICE_RESET) lost_ = true;
    }

    WindowSystem &system_;
    bool lost_ = false;
    char name_[128] = {};
    Com<ID3D11Device> device_;
    Com<ID3D11DeviceContext> context_;
    Com<IDXGIFactory2> factory_;
    Com<ID3D11VertexShader> vertex_;
    Com<ID3D11PixelShader> colors_, coverage_;
    Com<ID3D11InputLayout> layout_;
    Com<ID3D11BlendState> blend_;
    Com<ID3D11RasterizerState> raster_;
    Com<ID3D11DepthStencilState> depth_;
    Com<ID3D11SamplerState> linear_, nearest_;
    Com<ID3D11Buffer> constants_, vertices_, indices_;
    std::size_t vertex_bytes_ = 0, index_bytes_ = 0;
    Texture white_;
    Map<std::uint64_t, Texture> textures_;
    Map<WindowId, Target> targets_;
};

bool Direct3d11::start() {
    const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1, D3D_FEATURE_LEVEL_10_0};
    // The graphics card, or Windows' own software one (a remote or virtual machine).
    for (D3D_DRIVER_TYPE type : {D3D_DRIVER_TYPE_HARDWARE, D3D_DRIVER_TYPE_WARP}) {
        if (SUCCEEDED(D3D11CreateDevice(nullptr, type, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, levels,
                                        static_cast<UINT>(std::size(levels)), D3D11_SDK_VERSION, device_.put(),
                                        nullptr, context_.put())))
            break;
    }
    if (!device_) return false;
    Com<IDXGIDevice1> dxgi;
    Com<IDXGIAdapter> adapter;
    if (FAILED(device_->QueryInterface(IID_PPV_ARGS(dxgi.put()))) || FAILED(dxgi->GetAdapter(adapter.put())) ||
        FAILED(adapter->GetParent(IID_PPV_ARGS(factory_.put()))))
        return false;
    dxgi->SetMaximumFrameLatency(1);
    DXGI_ADAPTER_DESC about{};
    if (SUCCEEDED(adapter->GetDesc(&about)))
        WideCharToMultiByte(CP_UTF8, 0, about.Description, -1, name_, static_cast<int>(sizeof name_) - 1, nullptr, nullptr);

    auto compile = [](const char *entry, const char *model, Com<ID3DBlob> &out) {
        return SUCCEEDED(D3DCompile(shaders, sizeof shaders - 1, "finlet", nullptr, nullptr, entry, model,
                                    D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, out.put(), nullptr));
    };
    Com<ID3DBlob> v, c, a;
    if (!compile("vertex", "vs_4_0", v) || !compile("colors", "ps_4_0", c) || !compile("coverage", "ps_4_0", a))
        return false;
    const D3D11_INPUT_ELEMENT_DESC elements[] = {
        {"POSITION", 0, DXGI_FORMAT_R32G32_FLOAT, 0, offsetof(Vertex, pos), D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, offsetof(Vertex, uv), D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"COLOR", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, offsetof(Vertex, color), D3D11_INPUT_PER_VERTEX_DATA, 0}};
    D3D11_BLEND_DESC blend{};
    blend.RenderTarget[0] = {TRUE, D3D11_BLEND_ONE, D3D11_BLEND_INV_SRC_ALPHA, D3D11_BLEND_OP_ADD, D3D11_BLEND_ONE,
                             D3D11_BLEND_INV_SRC_ALPHA, D3D11_BLEND_OP_ADD, D3D11_COLOR_WRITE_ENABLE_ALL};
    D3D11_RASTERIZER_DESC raster{};
    raster.FillMode = D3D11_FILL_SOLID;
    raster.CullMode = D3D11_CULL_NONE;
    raster.ScissorEnable = TRUE;
    // (No `MultisampleEnable`: it is for lines, but a driver lost samples with it where shapes meet.)
    raster.DepthClipEnable = TRUE;
    D3D11_DEPTH_STENCIL_DESC depth{};
    D3D11_SAMPLER_DESC sampler{};
    sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    sampler.ComparisonFunc = D3D11_COMPARISON_NEVER;
    sampler.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    D3D11_SAMPLER_DESC square = sampler;
    square.Filter = D3D11_FILTER_MIN_LINEAR_MAG_MIP_POINT;
    D3D11_BUFFER_DESC constants{16, D3D11_USAGE_DYNAMIC, D3D11_BIND_CONSTANT_BUFFER, D3D11_CPU_ACCESS_WRITE, 0, 0};
    bool ok = SUCCEEDED(device_->CreateVertexShader(v->GetBufferPointer(), v->GetBufferSize(), nullptr, vertex_.put())) &&
              SUCCEEDED(device_->CreatePixelShader(c->GetBufferPointer(), c->GetBufferSize(), nullptr, colors_.put())) &&
              SUCCEEDED(device_->CreatePixelShader(a->GetBufferPointer(), a->GetBufferSize(), nullptr, coverage_.put())) &&
              SUCCEEDED(device_->CreateInputLayout(elements, 3, v->GetBufferPointer(), v->GetBufferSize(), layout_.put())) &&
              SUCCEEDED(device_->CreateBlendState(&blend, blend_.put())) &&
              SUCCEEDED(device_->CreateRasterizerState(&raster, raster_.put())) &&
              SUCCEEDED(device_->CreateDepthStencilState(&depth, depth_.put())) &&
              SUCCEEDED(device_->CreateSamplerState(&sampler, linear_.put())) &&
              SUCCEEDED(device_->CreateSamplerState(&square, nearest_.put())) &&
              SUCCEEDED(device_->CreateBuffer(&constants, nullptr, constants_.put()));
    if (!ok) return false;
    const std::uint8_t white[4] = {255, 255, 255, 255};
    TextureRequest r;
    r.id = TextureId::finlet_texture(0);
    r.width = r.height = 1;
    r.pixels = white;
    r.row_bytes = 4;
    apply(r);
    auto made = textures_.find(0);
    if (made == textures_.end()) return false;
    white_ = std::move(made->second);
    textures_.erase(made);
    return target(0, system_.framebuffer_size(0)) != nullptr;
}

void Direct3d11::forget_window(WindowId window) {
    context_->OMSetRenderTargets(0, nullptr, nullptr);
    targets_.erase(window);
    context_->Flush();    // (the window's buffers go now, not at some later frame)
}

Direct3d11::Target *Direct3d11::target(WindowId window, WindowSystem::Pixels size) {
    auto hwnd = static_cast<HWND>(system_.native(window).window);
    if (!hwnd || size.width == 0 || size.height == 0) return nullptr;
    Target &t = targets_[window];
    if (!t.chain) {
        DXGI_SWAP_CHAIN_DESC1 d{};
        d.Width = size.width;
        d.Height = size.height;
        d.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        d.SampleDesc.Count = 1;
        d.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        d.BufferCount = 2;
        d.Scaling = DXGI_SCALING_NONE;
        d.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
        HRESULT r = factory_->CreateSwapChainForHwnd(device_.get(), hwnd, &d, nullptr, nullptr, t.chain.put());
        if (FAILED(r)) {    // before Windows 10
            d.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
            d.Scaling = DXGI_SCALING_STRETCH;
            r = factory_->CreateSwapChainForHwnd(device_.get(), hwnd, &d, nullptr, nullptr, t.chain.put());
        }
        if (FAILED(r)) {
            check(r);
            targets_.erase(window);
            return nullptr;
        }
        factory_->MakeWindowAssociation(hwnd, DXGI_MWA_NO_ALT_ENTER | DXGI_MWA_NO_WINDOW_CHANGES);
    } else if (t.width != size.width || t.height != size.height) {
        context_->OMSetRenderTargets(0, nullptr, nullptr);
        HRESULT r = t.chain->ResizeBuffers(0, size.width, size.height, DXGI_FORMAT_UNKNOWN, 0);
        if (FAILED(r)) {
            check(r);
            return nullptr;
        }
    }
    if (t.width != size.width || t.height != size.height) {
        D3D11_TEXTURE2D_DESC d{};
        d.Width = size.width;
        d.Height = size.height;
        d.MipLevels = d.ArraySize = 1;
        d.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        d.SampleDesc.Count = 4;
        d.BindFlags = D3D11_BIND_RENDER_TARGET;
        t.drawn = false;
        t.width = t.height = 0;
        if (FAILED(device_->CreateTexture2D(&d, nullptr, t.color.put())) ||
            FAILED(device_->CreateRenderTargetView(t.color.get(), nullptr, t.view.put())))
            return nullptr;
        t.width = size.width;
        t.height = size.height;
    }
    return &t;
}

void Direct3d11::apply(const TextureRequest &r) {
    if (r.id.owner != TextureId::Owner::finlet) return;
    if (r.kind == TextureRequest::Kind::destroy) {
        textures_.erase(r.id.value);
        return;
    }
    if (r.kind == TextureRequest::Kind::create) {
        D3D11_TEXTURE2D_DESC d{};
        d.Width = r.width;
        d.Height = r.height;
        d.MipLevels = d.ArraySize = 1;
        d.Format = r.format == TextureFormat::rgba8 ? DXGI_FORMAT_R8G8B8A8_UNORM : DXGI_FORMAT_R8_UNORM;
        d.SampleDesc.Count = 1;
        d.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        D3D11_SUBRESOURCE_DATA data{r.pixels, r.row_bytes, 0};
        Texture t;
        t.format = r.format;
        t.filter = r.filter;
        t.width = r.width;
        t.height = r.height;
        textures_.erase(r.id.value);
        HRESULT made = device_->CreateTexture2D(&d, r.pixels ? &data : nullptr, t.texture.put());
        if (SUCCEEDED(made)) made = device_->CreateShaderResourceView(t.texture.get(), nullptr, t.view.put());
        if (FAILED(made)) {
            check(made);
            return;
        }
        textures_.emplace(r.id.value, std::move(t));
        return;
    }
    auto it = textures_.find(r.id.value);
    if (it == textures_.end() || !r.pixels || !fits(r, it->second.width, it->second.height)) return;
    D3D11_BOX box{r.x, r.y, 0, r.x + r.width, r.y + r.height, 1};
    context_->UpdateSubresource(it->second.texture.get(), 0, &box, r.pixels, r.row_bytes, 0);
}

bool Direct3d11::room(Com<ID3D11Buffer> &buffer, std::size_t &size, std::size_t need, UINT bind) {
    if (buffer && size >= need) return true;
    std::size_t bytes = std::max<std::size_t>(need + need / 2, 65536);
    if (bytes > 0xFFFFFFF0u) return false;
    D3D11_BUFFER_DESC d{static_cast<UINT>(bytes), D3D11_USAGE_DYNAMIC, bind, D3D11_CPU_ACCESS_WRITE, 0, 0};
    HRESULT r = device_->CreateBuffer(&d, nullptr, buffer.put());
    check(r);
    size = SUCCEEDED(r) ? bytes : 0;
    return SUCCEEDED(r);
}

/* All of a window's lists, one after another. */
bool Direct3d11::upload(ID3D11Buffer *buffer, const DrawData &d, bool vertices) {
    D3D11_MAPPED_SUBRESOURCE m;
    if (FAILED(context_->Map(buffer, 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) return false;
    auto *to = static_cast<std::byte *>(m.pData);
    for (const DrawList *list : d.lists) {
        if (!list) continue;
        auto bytes = vertices ? std::as_bytes(list->vertices()) : std::as_bytes(list->indices());
        if (!bytes.empty()) std::memcpy(to, bytes.data(), bytes.size());
        to += bytes.size();
    }
    context_->Unmap(buffer, 0);
    return true;
}

void Direct3d11::draw(const DrawData &d) {
    Target *t = target(d.window, system_.framebuffer_size(d.window));
    if (!t) return;
    const float *c = options.clear_color;
    const float clear[4] = {c[0] * c[3], c[1] * c[3], c[2] * c[3], c[3]};
    context_->ClearRenderTargetView(t->view.get(), clear);

    std::size_t vertex_bytes = 0, index_bytes = 0;
    for (const DrawList *list : d.lists)
        if (list) {
            vertex_bytes += list->vertices().size_bytes();
            index_bytes += list->indices().size_bytes();
        }
    if (index_bytes > 0 && room(vertices_, vertex_bytes_, vertex_bytes, D3D11_BIND_VERTEX_BUFFER) &&
        room(indices_, index_bytes_, index_bytes, D3D11_BIND_INDEX_BUFFER) && upload(vertices_.get(), d, true) &&
        upload(indices_.get(), d, false)) {
        D3D11_MAPPED_SUBRESOURCE m;
        if (SUCCEEDED(context_->Map(constants_.get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) {
            basic::Vec2 scale = projection(d, t->width, t->height);
            std::memcpy(m.pData, &scale, sizeof scale);
            context_->Unmap(constants_.get(), 0);
        }
        context_->OMSetRenderTargets(1, t->view.address(), nullptr);
        D3D11_VIEWPORT view{0, 0, static_cast<float>(t->width), static_cast<float>(t->height), 0, 1};
        context_->RSSetViewports(1, &view);
        context_->RSSetState(raster_.get());
        context_->OMSetBlendState(blend_.get(), nullptr, 0xFFFFFFFF);
        context_->OMSetDepthStencilState(depth_.get(), 0);
        context_->IASetInputLayout(layout_.get());
        context_->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        UINT stride = sizeof(Vertex), offset = 0;
        context_->IASetVertexBuffers(0, 1, vertices_.address(), &stride, &offset);
        context_->IASetIndexBuffer(indices_.get(), DXGI_FORMAT_R32_UINT, 0);
        context_->VSSetShader(vertex_.get(), nullptr, 0);
        context_->VSSetConstantBuffers(0, 1, constants_.address());
        // (what a program may have left on)
        context_->GSSetShader(nullptr, nullptr, 0);
        context_->HSSetShader(nullptr, nullptr, 0);
        context_->DSSetShader(nullptr, nullptr, 0);
        context_->SetPredication(nullptr, FALSE);
        float pixels = d.scale > 0.0f ? d.scale : 1.0f;
        UINT first_index = 0;
        INT first_vertex = 0;
        for (const DrawList *list : d.lists) {
            if (!list) continue;
            for (const DrawCmd &cmd : list->commands()) {
                Scissor s = scissor(cmd.clip, pixels, t->width, t->height);
                if (cmd.index_count == 0 || s.empty()) continue;
                ID3D11ShaderResourceView *view_of = white_.view.get();
                bool coverage = false, nearest = false;
                if (cmd.texture.owner == TextureId::Owner::program) {
                    view_of = reinterpret_cast<ID3D11ShaderResourceView *>(static_cast<std::uintptr_t>(cmd.texture.value));
                } else if (cmd.texture.owner == TextureId::Owner::finlet) {
                    auto it = textures_.find(cmd.texture.value);
                    if (it == textures_.end()) continue;
                    view_of = it->second.view.get();
                    coverage = it->second.format == TextureFormat::a8;
                    nearest = it->second.filter == TextureFilter::nearest;
                }
                context_->PSSetShader(coverage ? coverage_.get() : colors_.get(), nullptr, 0);
                context_->PSSetShaderResources(0, 1, &view_of);
                context_->PSSetSamplers(0, 1, nearest ? nearest_.address() : linear_.address());
                D3D11_RECT clip{s.x, s.y, s.x + s.width, s.y + s.height};
                context_->RSSetScissorRects(1, &clip);
                context_->DrawIndexed(cmd.index_count, first_index + cmd.index_offset, first_vertex);
            }
            first_index += static_cast<UINT>(list->indices().size());
            first_vertex += static_cast<INT>(list->vertices().size());
        }
    }
    Com<ID3D11Texture2D> back;
    if (SUCCEEDED(t->chain->GetBuffer(0, IID_PPV_ARGS(back.put())))) {
        context_->ResolveSubresource(back.get(), 0, t->color.get(), 0, DXGI_FORMAT_R8G8B8A8_UNORM);
        t->drawn = true;
    }
}

void Direct3d11::render(const Frame &frame) {
    if (lost_) return;
    for (const TextureRequest &r : frame.textures) apply(r);
    for (const DrawData &d : frame.windows) draw(d);
    // Of several windows only the last waits for the screen, or each would for a frame.
    std::size_t left = frame.windows.size();
    for (const DrawData &d : frame.windows) {
        --left;
        auto it = targets_.find(d.window);
        if (it != targets_.end() && it->second.drawn) check(it->second.chain->Present(options.vsync && left == 0 ? 1 : 0, 0));
    }
}

bool Direct3d11::capture(WindowId window, Vector<std::uint8_t> &pixels, std::uint32_t &width, std::uint32_t &height) {
    auto it = targets_.find(window);
    if (it == targets_.end() || !it->second.drawn) return false;
    const Target &t = it->second;
    D3D11_TEXTURE2D_DESC d{};
    d.Width = t.width;
    d.Height = t.height;
    d.MipLevels = d.ArraySize = 1;
    d.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    d.SampleDesc.Count = 1;
    Com<ID3D11Texture2D> resolved, read;
    if (FAILED(device_->CreateTexture2D(&d, nullptr, resolved.put()))) return false;
    d.Usage = D3D11_USAGE_STAGING;
    d.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    if (FAILED(device_->CreateTexture2D(&d, nullptr, read.put()))) return false;
    context_->ResolveSubresource(resolved.get(), 0, t.color.get(), 0, d.Format);
    context_->CopyResource(read.get(), resolved.get());
    D3D11_MAPPED_SUBRESOURCE m;
    if (FAILED(context_->Map(read.get(), 0, D3D11_MAP_READ, 0, &m))) return false;
    width = t.width;
    height = t.height;
    std::size_t row = std::size_t{width} * 4;
    pixels.resize(row * height);
    for (std::uint32_t y = 0; y < height; ++y)
        std::memcpy(pixels.data() + y * row, static_cast<const std::byte *>(m.pData) + std::size_t{y} * m.RowPitch, row);
    context_->Unmap(read.get(), 0);
    return true;
}

}  // namespace

std::unique_ptr<WindowRenderer> make_direct3d11(WindowSystem &system, const RendererOptions &options) {
    auto r = std::make_unique<Direct3d11>(system);
    r->options = options;
    if (!r->start()) return nullptr;
    return r;
}

}  // namespace finlet::render
