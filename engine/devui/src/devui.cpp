// nether::devui (devui.h): Dear ImGui on SDL3 (imgui_impl_sdl3 for input) with our
// own SDL_GPU renderer: ImGui's vertex layout (pos, uv, rgba8) is the sprite batch's,
// so the engine's sprite shaders draw it. Textures (the font atlas and anything ImGui
// asks for) are engine textures; ImTextureID is a gfx::Texture id.

#include "nether/devui/devui.h"

#include "gfx/gfx_internal.h"
#include "nether/core/log.h"
#include "nether/core/math.h"
#include "nether/core/memory.h"
#include "nether/gfx/shader.h"
#include "sprite_frag.h"
#include "sprite_vert.h"

#include <imgui_impl_sdl3.h>

#include <SDL3/SDL.h>

namespace nether::devui {
namespace {

struct State {
    bool                      ready    = false;
    bool                      platform = false;  // imgui_impl_sdl3 (a window) or headless
    SDL_GPUShader*            vs       = nullptr;
    SDL_GPUShader*            fs       = nullptr;
    SDL_GPUGraphicsPipeline*  pipeline = nullptr;  // for the swapchain's format
    SDL_GPUGraphicsPipeline*  pipeline_rgba = nullptr;  // for engine textures (render_to)
    SDL_GPUBuffer*            vbuf     = nullptr;
    SDL_GPUBuffer*            ibuf     = nullptr;
    SDL_GPUTransferBuffer*    tbuf     = nullptr;
    u32                       vcap = 0, icap = 0, tcap = 0;  // bytes
};
State g;

void* imgui_alloc(size_t size, void*) { return mem::alloc(size); }
void  imgui_free(void* ptr, void*) { mem::free(ptr); }

SDL_GPUGraphicsPipeline* create_pipeline(SDL_GPUTextureFormat format) {
    SDL_GPUDevice* dev = gfx::device();
    if (!g.vs) g.vs = gfx::create_shader(nether_shaders::sprite_vert);
    if (!g.fs) g.fs = gfx::create_shader(nether_shaders::sprite_frag);
    if (!g.vs || !g.fs) return nullptr;

    SDL_GPUColorTargetDescription target = {};
    target.format                        = format;
    SDL_GPUColorTargetBlendState& bs     = target.blend_state;
    bs.enable_blend                      = true;
    bs.src_color_blendfactor             = SDL_GPU_BLENDFACTOR_SRC_ALPHA;
    bs.dst_color_blendfactor             = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
    bs.color_blend_op                    = SDL_GPU_BLENDOP_ADD;
    bs.src_alpha_blendfactor             = SDL_GPU_BLENDFACTOR_ONE;
    bs.dst_alpha_blendfactor             = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
    bs.alpha_blend_op                    = SDL_GPU_BLENDOP_ADD;

    SDL_GPUVertexBufferDescription buffer = {};
    buffer.slot                           = 0;
    buffer.pitch                          = sizeof(ImDrawVert);
    buffer.input_rate                     = SDL_GPU_VERTEXINPUTRATE_VERTEX;
    SDL_GPUVertexAttribute attributes[3]  = {};
    attributes[0]                         = {0, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2, offsetof(ImDrawVert, pos)};
    attributes[1]                         = {1, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2, offsetof(ImDrawVert, uv)};
    attributes[2]                         = {2, 0, SDL_GPU_VERTEXELEMENTFORMAT_UBYTE4_NORM, offsetof(ImDrawVert, col)};

    SDL_GPUGraphicsPipelineCreateInfo info             = {};
    info.vertex_shader                                 = g.vs;
    info.fragment_shader                               = g.fs;
    info.vertex_input_state.vertex_buffer_descriptions = &buffer;
    info.vertex_input_state.num_vertex_buffers         = 1;
    info.vertex_input_state.vertex_attributes          = attributes;
    info.vertex_input_state.num_vertex_attributes      = 3;
    info.primitive_type                                = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
    info.rasterizer_state.cull_mode                    = SDL_GPU_CULLMODE_NONE;
    info.target_info.color_target_descriptions         = &target;
    info.target_info.num_color_targets                 = 1;
    SDL_GPUGraphicsPipeline* pipeline = SDL_CreateGPUGraphicsPipeline(dev, &info);
    if (!pipeline) NETHER_ERROR("devui: SDL_CreateGPUGraphicsPipeline failed: %s", SDL_GetError());
    return pipeline;
}

// Grows a GPU buffer to hold `bytes`.
bool ensure_buffer(SDL_GPUBuffer*& buffer, u32& capacity, u32 bytes, SDL_GPUBufferUsageFlags usage) {
    if (bytes <= capacity && buffer) return true;
    if (buffer) SDL_ReleaseGPUBuffer(gfx::device(), buffer);
    capacity = SDL_max(bytes, capacity * 2);
    SDL_GPUBufferCreateInfo info = {};
    info.usage                   = usage;
    info.size                    = capacity;
    buffer                       = SDL_CreateGPUBuffer(gfx::device(), &info);
    return buffer != nullptr;
}

// ImGui's texture requests (the font atlas grows and changes as glyphs are needed).
void update_textures(ImDrawData* data) {
    if (!data->Textures) return;
    for (ImTextureData* tex : *data->Textures) {
        if (tex->Status == ImTextureStatus_WantCreate) {
            gfx::TextureDesc desc;
            desc.width  = static_cast<u32>(tex->Width);
            desc.height = static_cast<u32>(tex->Height);
            desc.filter = gfx::Filter::Linear;
            desc.pixels = tex->GetPixels();
            const gfx::Texture t = gfx::create_texture(desc);
            tex->SetTexID(static_cast<ImTextureID>(t.id));
            tex->SetStatus(ImTextureStatus_OK);
        } else if (tex->Status == ImTextureStatus_WantUpdates) {
            gfx::update_texture({static_cast<u32>(tex->TexID)}, tex->GetPixels());  // whole texture: small and rare
            tex->SetStatus(ImTextureStatus_OK);
        } else if (tex->Status == ImTextureStatus_WantDestroy && tex->UnusedFrames > 0) {
            gfx::destroy_texture({static_cast<u32>(tex->TexID)});
            tex->SetTexID(ImTextureID_Invalid);
            tex->SetStatus(ImTextureStatus_Destroyed);
        }
    }
}

}  // namespace

bool init(SDL_Window* window) {
    if (g.ready) return true;
    ImGui::SetAllocatorFunctions(imgui_alloc, imgui_free);
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;  // tools lay themselves out; nothing written next to the game
    io.BackendRendererName = "nether_sdlgpu";
    io.BackendFlags |= ImGuiBackendFlags_RendererHasVtxOffset | ImGuiBackendFlags_RendererHasTextures;
    ImGui::StyleColorsDark();
    g.pipeline = window ? create_pipeline(gfx::detail::swapchain_format()) : nullptr;
    g.platform = window && ImGui_ImplSDL3_InitForSDLGPU(window);
    if (window && (!g.platform || !g.pipeline)) {
        NETHER_ERROR("devui: init failed");
        return false;
    }
    g.ready = true;
    return true;
}

void shutdown() {
    if (!ImGui::GetCurrentContext()) return;
    SDL_GPUDevice* dev = gfx::device();
    for (ImTextureData* tex : ImGui::GetPlatformIO().Textures) {
        if (tex->TexID != ImTextureID_Invalid) gfx::destroy_texture({static_cast<u32>(tex->TexID)});
        tex->SetTexID(ImTextureID_Invalid);
        tex->SetStatus(ImTextureStatus_Destroyed);
    }
    if (g.pipeline) SDL_ReleaseGPUGraphicsPipeline(dev, g.pipeline);
    if (g.pipeline_rgba) SDL_ReleaseGPUGraphicsPipeline(dev, g.pipeline_rgba);
    if (g.vs) SDL_ReleaseGPUShader(dev, g.vs);
    if (g.fs) SDL_ReleaseGPUShader(dev, g.fs);
    if (g.vbuf) SDL_ReleaseGPUBuffer(dev, g.vbuf);
    if (g.ibuf) SDL_ReleaseGPUBuffer(dev, g.ibuf);
    if (g.tbuf) SDL_ReleaseGPUTransferBuffer(dev, g.tbuf);
    if (g.platform) ImGui_ImplSDL3_Shutdown();
    ImGui::DestroyContext();
    g = State();
}

void process_event(const SDL_Event& event) {
    if (g.platform) ImGui_ImplSDL3_ProcessEvent(&event);
}

void new_frame() {
    if (!g.ready) return;
    if (g.platform) {
        ImGui_ImplSDL3_NewFrame();
    } else {  // headless (tests): a fixed display
        ImGuiIO& io = ImGui::GetIO();
        if (io.DisplaySize.x <= 0) io.DisplaySize = ImVec2(320, 240);
        io.DeltaTime = 1.0f / 60.0f;
    }
    ImGui::NewFrame();
}

bool wants_mouse() { return g.ready && ImGui::GetIO().WantCaptureMouse; }
bool wants_keyboard() { return g.ready && ImGui::GetIO().WantCaptureKeyboard; }

namespace {

void render_data(ImDrawData* data, SDL_GPUCommandBuffer* cmd, SDL_GPUTexture* target, SDL_GPUGraphicsPipeline* pipeline) {
    if (!cmd || !target || !pipeline || data->TotalVtxCount == 0) return;
    gfx::Frame frame;
    frame.cmd    = cmd;
    frame.target = target;

    // upload every list's vertices and indices in one go
    const u32 vbytes = static_cast<u32>(data->TotalVtxCount) * sizeof(ImDrawVert);
    const u32 ibytes = static_cast<u32>(data->TotalIdxCount) * sizeof(ImDrawIdx);
    SDL_GPUDevice* dev = gfx::device();
    if (!ensure_buffer(g.vbuf, g.vcap, vbytes, SDL_GPU_BUFFERUSAGE_VERTEX) ||
        !ensure_buffer(g.ibuf, g.icap, ibytes, SDL_GPU_BUFFERUSAGE_INDEX)) {
        return;
    }
    if (!g.tbuf || g.tcap < vbytes + ibytes) {
        if (g.tbuf) SDL_ReleaseGPUTransferBuffer(dev, g.tbuf);
        g.tcap                            = SDL_max(vbytes + ibytes, g.tcap * 2);
        SDL_GPUTransferBufferCreateInfo t = {};
        t.usage                           = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
        t.size                            = g.tcap;
        g.tbuf                            = SDL_CreateGPUTransferBuffer(dev, &t);
        if (!g.tbuf) return;
    }
    u8* mapped = static_cast<u8*>(SDL_MapGPUTransferBuffer(dev, g.tbuf, true));
    if (!mapped) return;
    u8* vdst = mapped;
    u8* idst = mapped + vbytes;
    for (const ImDrawList* list : data->CmdLists) {
        SDL_memcpy(vdst, list->VtxBuffer.Data, static_cast<usize>(list->VtxBuffer.Size) * sizeof(ImDrawVert));
        SDL_memcpy(idst, list->IdxBuffer.Data, static_cast<usize>(list->IdxBuffer.Size) * sizeof(ImDrawIdx));
        vdst += static_cast<usize>(list->VtxBuffer.Size) * sizeof(ImDrawVert);
        idst += static_cast<usize>(list->IdxBuffer.Size) * sizeof(ImDrawIdx);
    }
    SDL_UnmapGPUTransferBuffer(dev, g.tbuf);
    SDL_GPUCopyPass*          copy = SDL_BeginGPUCopyPass(frame.cmd);
    SDL_GPUTransferBufferLocation src  = {g.tbuf, 0};
    SDL_GPUBufferRegion            dst  = {g.vbuf, 0, vbytes};
    SDL_UploadToGPUBuffer(copy, &src, &dst, true);
    src = {g.tbuf, vbytes};
    dst = {g.ibuf, 0, ibytes};
    SDL_UploadToGPUBuffer(copy, &src, &dst, true);
    SDL_EndGPUCopyPass(copy);

    // draw over what the frame already has
    SDL_GPUColorTargetInfo color = {};
    color.texture                = frame.target;
    color.load_op                = SDL_GPU_LOADOP_LOAD;
    color.store_op               = SDL_GPU_STOREOP_STORE;
    SDL_GPURenderPass* pass      = SDL_BeginGPURenderPass(frame.cmd, &color, 1, nullptr);
    SDL_BindGPUGraphicsPipeline(pass, pipeline);
    const f32 scale_x = data->FramebufferScale.x, scale_y = data->FramebufferScale.y;
    const f32 fb_w = data->DisplaySize.x * scale_x, fb_h = data->DisplaySize.y * scale_y;
    const SDL_GPUViewport viewport = {0, 0, fb_w, fb_h, 0, 1};
    SDL_SetGPUViewport(pass, &viewport);
    const f32  l = data->DisplayPos.x, t = data->DisplayPos.y;
    const Mat4 projection = ortho(l, l + data->DisplaySize.x, t + data->DisplaySize.y, t);
    SDL_PushGPUVertexUniformData(frame.cmd, 0, &projection, sizeof(projection));
    const SDL_GPUBufferBinding vb = {g.vbuf, 0};
    const SDL_GPUBufferBinding ib = {g.ibuf, 0};
    SDL_BindGPUVertexBuffers(pass, 0, &vb, 1);
    SDL_BindGPUIndexBuffer(pass, &ib, sizeof(ImDrawIdx) == 2 ? SDL_GPU_INDEXELEMENTSIZE_16BIT : SDL_GPU_INDEXELEMENTSIZE_32BIT);

    u32 vtx_base = 0, idx_base = 0;
    for (const ImDrawList* list : data->CmdLists) {
        for (const ImDrawCmd& cmd : list->CmdBuffer) {
            if (cmd.UserCallback) {
                // the "reset render state" marker: nothing of ours to reset
                if (cmd.UserCallback != ImGui::GetPlatformIO().DrawCallback_ResetRenderState) cmd.UserCallback(list, &cmd);
                continue;
            }
            // clip rectangle in framebuffer pixels
            const f32 x0 = SDL_max(0.0f, (cmd.ClipRect.x - l) * scale_x), y0 = SDL_max(0.0f, (cmd.ClipRect.y - t) * scale_y);
            const f32 x1 = SDL_min(fb_w, (cmd.ClipRect.z - l) * scale_x), y1 = SDL_min(fb_h, (cmd.ClipRect.w - t) * scale_y);
            if (x1 <= x0 || y1 <= y0) continue;
            const SDL_Rect scissor = {static_cast<int>(x0), static_cast<int>(y0), static_cast<int>(x1 - x0), static_cast<int>(y1 - y0)};
            SDL_SetGPUScissor(pass, &scissor);
            const gfx::Texture    tex     = {static_cast<u32>(cmd.GetTexID())};
            SDL_GPUTexture*       gpu_tex = gfx::detail::texture_gpu(tex);
            SDL_GPUSampler*       sampler = gfx::detail::texture_sampler(tex);
            if (!gpu_tex || !sampler) continue;
            const SDL_GPUTextureSamplerBinding binding = {gpu_tex, sampler};
            SDL_BindGPUFragmentSamplers(pass, 0, &binding, 1);
            SDL_DrawGPUIndexedPrimitives(pass, cmd.ElemCount, 1, idx_base + cmd.IdxOffset, static_cast<i32>(vtx_base + cmd.VtxOffset), 0);
        }
        vtx_base += static_cast<u32>(list->VtxBuffer.Size);
        idx_base += static_cast<u32>(list->IdxBuffer.Size);
    }
    SDL_EndGPURenderPass(pass);
}

}  // namespace

void render(gfx::Frame& frame) {
    if (!g.ready) return;
    ImGui::Render();
    ImDrawData* data = ImGui::GetDrawData();
    update_textures(data);
    render_data(data, frame.cmd, frame.target, g.pipeline);
}

void render_to(gfx::Frame& frame, gfx::Texture target) {
    if (!g.ready) return;
    ImGui::Render();
    ImDrawData* data = ImGui::GetDrawData();
    update_textures(data);
    if (!g.pipeline_rgba) g.pipeline_rgba = create_pipeline(gfx::detail::kTextureFormat);
    render_data(data, frame.cmd, gfx::detail::texture_gpu(target), g.pipeline_rgba);
}

}  // namespace nether::devui
