#include <algorithm>
#include <cmath>
#include <cstring>

#include "finlet/sdl3.hpp"

namespace finlet::sdl3 {

Renderer::Renderer(Platform &platform, RendererOptions options) : platform_(platform), options_(options) {
    platform_.renderer_ = this;
}

Renderer::~Renderer() {
    for (auto &[id, target] : targets_) release(target);
    if (platform_.renderer_ == this) platform_.renderer_ = nullptr;
}

void Renderer::release(Target &target) {
    for (auto &[value, up] : target.textures)
        if (up.texture) SDL_DestroyTexture(up.texture);
    target.textures.clear();
    if (target.owned && target.renderer) SDL_DestroyRenderer(target.renderer);
    target.renderer = nullptr;
}

void Renderer::forget_window(WindowId window) {
    auto it = targets_.find(window);
    if (it == targets_.end()) return;
    release(it->second);
    targets_.erase(it);
}

void Renderer::forget_uploads(WindowId window) {
    auto it = targets_.find(window);
    if (it == targets_.end()) return;
    for (auto &[value, up] : it->second.textures)
        if (up.texture) SDL_DestroyTexture(up.texture);
    it->second.textures.clear();
}

SDL_Renderer *Renderer::renderer(WindowId window) {
    auto it = targets_.find(window);
    if (it != targets_.end()) return it->second.renderer;
    SDL_Window *w = platform_.window(window);
    if (!w) return nullptr;
    Target t;
    t.renderer = SDL_GetRenderer(w);   // the program's own, if it made one
    if (!t.renderer) {
        t.renderer = SDL_CreateRenderer(w, nullptr);
        t.owned = true;
    }
    if (!t.renderer) return nullptr;
    // SDL's software renderer cannot blend premultiplied textures in triangles: it
    // gets straight alpha (SDL_BLENDMODE_BLEND), which gives the same colours.
    const char *name = SDL_GetRendererName(t.renderer);
    t.straight = name && std::strcmp(name, SDL_SOFTWARE_RENDERER) == 0;
    return targets_.emplace(window, std::move(t)).first->second.renderer;
}

void Renderer::apply(const TextureRequest &r) {
    if (r.id.owner != TextureId::Owner::finlet) return;
    if (r.kind == TextureRequest::Kind::destroy) {
        textures_.erase(r.id.value);
        for (auto &[id, target] : targets_) {
            auto it = target.textures.find(r.id.value);
            if (it == target.textures.end()) continue;
            if (it->second.texture) SDL_DestroyTexture(it->second.texture);
            target.textures.erase(it);
        }
        return;
    }
    Texture *tex = nullptr;
    std::uint32_t x = 0, y = 0;
    if (r.kind == TextureRequest::Kind::create) {
        Texture &t = textures_[r.id.value];
        t.format = r.format;
        t.filter = r.filter;
        t.width = r.width;
        t.height = r.height;
        t.rgba.assign(static_cast<std::size_t>(r.width) * r.height * 4, 0);
        tex = &t;
        // A texture made anew under a used id: uploads of the old one are stale.
        t.version += 1;
        for (auto &[id, target] : targets_) {
            auto it = target.textures.find(r.id.value);
            if (it == target.textures.end()) continue;
            if (it->second.texture) SDL_DestroyTexture(it->second.texture);
            target.textures.erase(it);
        }
    } else {
        auto it = textures_.find(r.id.value);
        if (it == textures_.end()) return;
        tex = &it->second;
        x = r.x;
        y = r.y;
    }
    if (!r.pixels) return;
    // Copy the region in, as premultiplied RGBA (a8: white with that coverage).
    std::uint32_t w = std::min(r.width, tex->width > x ? tex->width - x : 0);
    std::uint32_t h = std::min(r.height, tex->height > y ? tex->height - y : 0);
    for (std::uint32_t row = 0; row < h; ++row) {
        const std::uint8_t *src = r.pixels + static_cast<std::size_t>(row) * r.row_bytes;
        std::uint8_t *dst = tex->rgba.data() + ((static_cast<std::size_t>(y) + row) * tex->width + x) * 4;
        if (tex->format == TextureFormat::rgba8) {
            std::memcpy(dst, src, static_cast<std::size_t>(w) * 4);
        } else {
            for (std::uint32_t i = 0; i < w; ++i) std::memset(dst + i * 4, src[i], 4);
        }
    }
    tex->version += 1;
}

SDL_Texture *Renderer::texture_for(Target &target, TextureId id) {
    if (id.owner == TextureId::Owner::none) return nullptr;
    if (id.owner == TextureId::Owner::program) {
        auto *t = reinterpret_cast<SDL_Texture *>(static_cast<std::uintptr_t>(id.value));
        if (t) SDL_SetTextureBlendMode(t, target.straight ? SDL_BLENDMODE_BLEND : SDL_BLENDMODE_BLEND_PREMULTIPLIED);
        return t;
    }
    auto it = textures_.find(id.value);
    if (it == textures_.end()) return nullptr;
    const Texture &tex = it->second;
    Uploaded &up = target.textures[id.value];
    if (!up.texture) {
        up.texture = SDL_CreateTexture(target.renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC,
                                       static_cast<int>(tex.width), static_cast<int>(tex.height));
        if (!up.texture) return nullptr;
        SDL_SetTextureBlendMode(up.texture, target.straight ? SDL_BLENDMODE_BLEND : SDL_BLENDMODE_BLEND_PREMULTIPLIED);
        SDL_SetTextureScaleMode(up.texture, tex.filter == TextureFilter::nearest ? SDL_SCALEMODE_NEAREST : SDL_SCALEMODE_LINEAR);
        up.version = 0;
    }
    if (up.version != tex.version) {
        const std::uint8_t *pixels = tex.rgba.data();
        if (target.straight) {
            straight_.assign(tex.rgba.begin(), tex.rgba.end());
            for (std::size_t i = 0; i + 3 < straight_.size(); i += 4) {
                unsigned a = straight_[i + 3];
                for (std::size_t c = 0; c < 3; ++c)
                    straight_[i + c] = a == 0 ? 0 : static_cast<std::uint8_t>(std::min(255u, (straight_[i + c] * 255u + a / 2) / a));
            }
            pixels = straight_.data();
        }
        SDL_UpdateTexture(up.texture, nullptr, pixels, static_cast<int>(tex.width * 4));
        up.version = tex.version;
    }
    return up.texture;
}

void Renderer::render(const Frame &frame) {
    for (const TextureRequest &r : frame.textures) apply(r);
    for (const DrawData &d : frame.windows) draw_window(d);
}

void Renderer::draw_window(const DrawData &data) {
    SDL_Renderer *r = renderer(data.window);
    if (!r) return;
    Target &target = targets_[data.window];

    SDL_BlendMode old_mode = SDL_BLENDMODE_NONE;
    SDL_GetRenderDrawBlendMode(r, &old_mode);
    if (options_.clear) {
        const float *c = options_.clear_color;
        SDL_SetRenderDrawColorFloat(r, c[0] * c[3], c[1] * c[3], c[2] * c[3], c[3]);
        SDL_SetRenderClipRect(r, nullptr);
        SDL_RenderClear(r);
    }
    SDL_SetRenderDrawBlendMode(r, target.straight ? SDL_BLENDMODE_BLEND : SDL_BLENDMODE_BLEND_PREMULTIPLIED);

    int out_w = 0, out_h = 0;
    SDL_GetCurrentRenderOutputSize(r, &out_w, &out_h);
    const float scale = data.scale > 0.0f ? data.scale : 1.0f;

    for (const DrawList *list : data.lists) {
        if (!list || list->commands().empty()) continue;
        const auto &verts = list->vertices();
        xy_.resize(verts.size() * 2);
        colors_.resize(verts.size());
        for (std::size_t i = 0; i < verts.size(); ++i) {
            xy_[i * 2] = verts[i].pos.x * scale;
            xy_[i * 2 + 1] = verts[i].pos.y * scale;
            std::uint32_t c = verts[i].color;
            float a = static_cast<float>(c >> 24) / 255.0f;
            float k = target.straight ? (a > 0.0f ? 1.0f / a : 0.0f) : 1.0f;   // back to straight alpha
            colors_[i] = {std::min(1.0f, static_cast<float>(c & 0xff) / 255.0f * k),
                          std::min(1.0f, static_cast<float>((c >> 8) & 0xff) / 255.0f * k),
                          std::min(1.0f, static_cast<float>((c >> 16) & 0xff) / 255.0f * k), a};
        }
        const float *uv = &verts.data()->uv.x;
        for (const DrawCmd &cmd : list->commands()) {
            if (cmd.index_count == 0) continue;
            // The scissor: outwards to whole pixels, then inside the framebuffer.
            float l = std::floor(cmd.clip.x * scale), t = std::floor(cmd.clip.y * scale);
            float rr = std::ceil((cmd.clip.x + cmd.clip.w) * scale), b = std::ceil((cmd.clip.y + cmd.clip.h) * scale);
            l = std::max(l, 0.0f);
            t = std::max(t, 0.0f);
            rr = std::min(rr, static_cast<float>(out_w));
            b = std::min(b, static_cast<float>(out_h));
            if (!(rr > l) || !(b > t)) continue;
            SDL_Rect clip{static_cast<int>(l), static_cast<int>(t), static_cast<int>(rr - l), static_cast<int>(b - t)};
            SDL_SetRenderClipRect(r, &clip);
            SDL_RenderGeometryRaw(r, texture_for(target, cmd.texture), xy_.data(), 2 * sizeof(float),
                                  colors_.data(), sizeof(SDL_FColor), uv, sizeof(Vertex),
                                  static_cast<int>(verts.size()), list->indices().data() + cmd.index_offset,
                                  static_cast<int>(cmd.index_count), 4);
        }
    }
    SDL_SetRenderClipRect(r, nullptr);
    SDL_SetRenderDrawBlendMode(r, old_mode);
    if (options_.present) SDL_RenderPresent(r);
}

}  // namespace finlet::sdl3
