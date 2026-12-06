#include "gfx_internal.h"

#include "nether/core/fs.h"
#include "nether/core/log.h"
#include "stb_image_config.h"

namespace nether::gfx {
namespace {

// Handle layout: low 16 bits = slot index + 1, high 16 bits = generation.
struct Slot {
    SDL_GPUTexture* gpu           = nullptr;
    u32             width         = 0;
    u32             height        = 0;
    Filter          filter        = Filter::Linear;
    Wrap            wrap          = Wrap::Clamp;
    bool            render_target = false;
    bool            used          = false;
    u16             generation    = 1;
};

Array<Slot>     g_slots;
Array<u32>      g_free;
SDL_GPUSampler* g_samplers[4] = {};  // indexed by sampler_index(filter, wrap)
Texture         g_white;

Slot* lookup(Texture t) {
    const u32 index = t.id & 0xFFFF;
    if (index == 0 || index > g_slots.size()) return nullptr;
    Slot& s = g_slots[index - 1];
    if (!s.used || s.generation != (t.id >> 16)) return nullptr;
    return &s;
}

int sampler_index(Filter f, Wrap w) { return static_cast<int>(f) * 2 + static_cast<int>(w); }

SDL_GPUSampler* make_sampler(SDL_GPUFilter filter, SDL_GPUSamplerAddressMode address) {
    SDL_GPUSamplerCreateInfo info = {};
    info.min_filter               = filter;
    info.mag_filter               = filter;
    info.mipmap_mode              = SDL_GPU_SAMPLERMIPMAPMODE_NEAREST;
    info.address_mode_u           = address;
    info.address_mode_v           = address;
    info.address_mode_w           = address;
    SDL_GPUSampler* sampler       = SDL_CreateGPUSampler(device(), &info);
    if (!sampler) NETHER_ERROR("SDL_CreateGPUSampler failed: %s", SDL_GetError());
    return sampler;
}

bool upload(SDL_GPUTexture* gpu, u32 width, u32 height, const void* pixels) {
    const u32 bytes = width * height * 4;

    SDL_GPUTransferBufferCreateInfo tinfo = {};
    tinfo.usage                           = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
    tinfo.size                            = bytes;
    SDL_GPUTransferBuffer* transfer       = SDL_CreateGPUTransferBuffer(device(), &tinfo);
    if (!transfer) {
        NETHER_ERROR("SDL_CreateGPUTransferBuffer failed: %s", SDL_GetError());
        return false;
    }
    void* mapped = SDL_MapGPUTransferBuffer(device(), transfer, false);
    SDL_memcpy(mapped, pixels, bytes);
    SDL_UnmapGPUTransferBuffer(device(), transfer);

    SDL_GPUCommandBuffer* cmd  = SDL_AcquireGPUCommandBuffer(device());
    SDL_GPUCopyPass*      copy = SDL_BeginGPUCopyPass(cmd);

    SDL_GPUTextureTransferInfo src = {};
    src.transfer_buffer            = transfer;
    src.pixels_per_row             = width;
    src.rows_per_layer             = height;
    SDL_GPUTextureRegion dst       = {};
    dst.texture                    = gpu;
    dst.w                          = width;
    dst.h                          = height;
    dst.d                          = 1;
    SDL_UploadToGPUTexture(copy, &src, &dst, false);

    SDL_EndGPUCopyPass(copy);
    SDL_SubmitGPUCommandBuffer(cmd);
    SDL_ReleaseGPUTransferBuffer(device(), transfer);  // freed once the GPU is done with it
    return true;
}

}  // namespace

Texture create_texture(const TextureDesc& desc) {
    if (desc.width == 0 || desc.height == 0 || desc.width > 16384 || desc.height > 16384) {
        NETHER_ERROR("create_texture: invalid size %ux%u", desc.width, desc.height);
        return {};
    }

    SDL_GPUTextureCreateInfo info = {};
    info.type                     = SDL_GPU_TEXTURETYPE_2D;
    info.format                   = detail::kTextureFormat;
    info.usage                    = SDL_GPU_TEXTUREUSAGE_SAMPLER;
    if (desc.render_target) info.usage |= SDL_GPU_TEXTUREUSAGE_COLOR_TARGET;
    info.width                = desc.width;
    info.height               = desc.height;
    info.layer_count_or_depth = 1;
    info.num_levels           = 1;
    info.sample_count         = SDL_GPU_SAMPLECOUNT_1;

    SDL_GPUTexture* gpu = SDL_CreateGPUTexture(device(), &info);
    if (!gpu) {
        NETHER_ERROR("SDL_CreateGPUTexture failed: %s", SDL_GetError());
        return {};
    }
    if (desc.pixels && !upload(gpu, desc.width, desc.height, desc.pixels)) {
        SDL_ReleaseGPUTexture(device(), gpu);
        return {};
    }

    u32 index;
    if (!g_free.empty()) {
        index = g_free.back();
        g_free.pop();
    } else {
        if (g_slots.size() >= 0xFFFF) {
            NETHER_ERROR("create_texture: too many textures");
            SDL_ReleaseGPUTexture(device(), gpu);
            return {};
        }
        index = g_slots.size();
        g_slots.push(Slot{});
    }
    Slot& s         = g_slots[index];
    s.gpu           = gpu;
    s.width         = desc.width;
    s.height        = desc.height;
    s.filter        = desc.filter;
    s.wrap          = desc.wrap;
    s.render_target = desc.render_target;
    s.used          = true;
    return {(static_cast<u32>(s.generation) << 16) | (index + 1)};
}

bool decode_image(const void* data, usize size, Array<u8>& out_rgba, u32& width, u32& height) {
    out_rgba.clear();
    width = height = 0;
    if (!data || size == 0 || size > 0x7FFFFFFF) return false;
    int            w = 0, h = 0, channels = 0;
    unsigned char* pixels = stbi_load_from_memory(static_cast<const unsigned char*>(data), static_cast<int>(size),
                                                  &w, &h, &channels, 4);
    if (!pixels) {
        NETHER_ERROR("image decode failed: %s", stbi_failure_reason());
        return false;
    }
    width  = static_cast<u32>(w);
    height = static_cast<u32>(h);
    out_rgba.resize(width * height * 4);
    SDL_memcpy(out_rgba.data(), pixels, out_rgba.size());
    stbi_image_free(pixels);
    return true;
}

void set_texture_sampling(Texture texture, Filter filter, Wrap wrap) {
    if (Slot* s = lookup(texture)) {
        s->filter = filter;
        s->wrap   = wrap;
    }
}

Texture load_texture_from_memory(const void* data, usize size, Filter filter) {
    if (!data || size == 0 || size > 0x7FFFFFFF) {
        NETHER_ERROR("load_texture_from_memory: no data");
        return {};
    }
    int            w = 0, h = 0, channels = 0;
    unsigned char* pixels = stbi_load_from_memory(static_cast<const unsigned char*>(data), static_cast<int>(size),
                                                  &w, &h, &channels, 4);
    if (!pixels) {
        NETHER_ERROR("image decode failed: %s", stbi_failure_reason());
        return {};
    }
    TextureDesc desc;
    desc.width          = static_cast<u32>(w);
    desc.height         = static_cast<u32>(h);
    desc.filter         = filter;
    desc.pixels         = pixels;
    const Texture tex   = create_texture(desc);
    stbi_image_free(pixels);
    return tex;
}

Texture load_texture(const char* asset_path, Filter filter) {
    Array<u8> bytes;
    if (!fs::read_asset(asset_path, bytes)) return {};
    const Texture tex = load_texture_from_memory(bytes.data(), bytes.size(), filter);
    if (tex.id == 0) NETHER_ERROR("load_texture: failed to load '%s'", asset_path);
    return tex;
}

bool update_texture(Texture texture, const void* pixels) {
    const Slot* s = lookup(texture);
    if (!s || !pixels) return false;
    return upload(s->gpu, s->width, s->height, pixels);
}

void destroy_texture(Texture texture) {
    if (texture == g_white) return;  // engine-owned
    Slot* s = lookup(texture);
    if (!s) return;
    SDL_ReleaseGPUTexture(device(), s->gpu);
    s->gpu  = nullptr;
    s->used = false;
    s->generation = static_cast<u16>(s->generation == 0xFFFF ? 1 : s->generation + 1);
    g_free.push((texture.id & 0xFFFF) - 1);
}

bool texture_valid(Texture texture) { return lookup(texture) != nullptr; }

u32 texture_width(Texture texture) {
    const Slot* s = lookup(texture);
    return s ? s->width : 0;
}

u32 texture_height(Texture texture) {
    const Slot* s = lookup(texture);
    return s ? s->height : 0;
}

Texture white_texture() { return g_white; }

bool download_texture(Texture texture, Array<u8>& out_pixels) {
    const Slot* s = lookup(texture);
    if (!s) return false;
    const u32 bytes = s->width * s->height * 4;

    SDL_GPUTransferBufferCreateInfo tinfo = {};
    tinfo.usage                           = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD;
    tinfo.size                            = bytes;
    SDL_GPUTransferBuffer* transfer       = SDL_CreateGPUTransferBuffer(device(), &tinfo);
    if (!transfer) {
        NETHER_ERROR("SDL_CreateGPUTransferBuffer failed: %s", SDL_GetError());
        return false;
    }

    Frame            frame = begin_offscreen_frame();
    SDL_GPUCopyPass* copy  = SDL_BeginGPUCopyPass(frame.cmd);

    SDL_GPUTextureRegion src = {};
    src.texture              = s->gpu;
    src.w                    = s->width;
    src.h                    = s->height;
    src.d                    = 1;
    SDL_GPUTextureTransferInfo dst = {};
    dst.transfer_buffer            = transfer;
    dst.pixels_per_row             = s->width;
    dst.rows_per_layer             = s->height;
    SDL_DownloadFromGPUTexture(copy, &src, &dst);

    SDL_EndGPUCopyPass(copy);
    end_offscreen_frame(frame, /*wait=*/true);

    out_pixels.resize(bytes);
    const void* mapped = SDL_MapGPUTransferBuffer(device(), transfer, false);
    SDL_memcpy(out_pixels.data(), mapped, bytes);
    SDL_UnmapGPUTransferBuffer(device(), transfer);
    SDL_ReleaseGPUTransferBuffer(device(), transfer);
    return true;
}

namespace detail {

bool textures_init() {
    for (int fi = 0; fi < 2; ++fi) {
        for (int wi = 0; wi < 2; ++wi) {
            const auto f = static_cast<Filter>(fi);
            const auto w = static_cast<Wrap>(wi);
            g_samplers[sampler_index(f, w)] =
                make_sampler(f == Filter::Linear ? SDL_GPU_FILTER_LINEAR : SDL_GPU_FILTER_NEAREST,
                             w == Wrap::Repeat ? SDL_GPU_SAMPLERADDRESSMODE_REPEAT : SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE);
            if (!g_samplers[sampler_index(f, w)]) return false;
        }
    }

    const u32   white_pixel = 0xFFFFFFFFu;
    TextureDesc desc;
    desc.width   = 1;
    desc.height  = 1;
    desc.filter  = Filter::Nearest;
    desc.pixels  = &white_pixel;
    g_white      = create_texture(desc);
    return g_white.id != 0;
}

void textures_shutdown() {
    u32 leaked = 0;
    for (Slot& s : g_slots) {
        if (!s.used) continue;
        SDL_ReleaseGPUTexture(device(), s.gpu);
        ++leaked;
    }
    if (leaked > 1) {  // the white texture is expected
        NETHER_WARN("%u texture(s) not destroyed before shutdown", leaked - 1);
    }
    for (SDL_GPUSampler*& sampler : g_samplers) {
        if (sampler) SDL_ReleaseGPUSampler(device(), sampler);
        sampler = nullptr;
    }
    g_slots.reset();
    g_free.reset();
    g_white = {};
}

SDL_GPUTexture* texture_gpu(Texture texture) {
    const Slot* s = lookup(texture);
    return s ? s->gpu : nullptr;
}

SDL_GPUSampler* texture_sampler(Texture texture) {
    const Slot* s = lookup(texture);
    return s ? g_samplers[sampler_index(s->filter, s->wrap)] : nullptr;
}

bool texture_is_render_target(Texture texture) {
    const Slot* s = lookup(texture);
    return s && s->render_target;
}

}  // namespace detail
}  // namespace nether::gfx
