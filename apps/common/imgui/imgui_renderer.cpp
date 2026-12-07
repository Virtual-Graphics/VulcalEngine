#include "common/imgui/imgui_renderer.h"

#include "base/window.h"
#include "rhi/buffer.h"
#include "rhi/device.h"
#include "rhi/image.h"
#include "rhi/image_view.h"
#include "rhi/pipeline.h"
#include "rhi/sampler.h"

#include <SDL3/SDL.h>
#include <algorithm>
#include <array>
#include <backends/imgui_impl_sdl3.h>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/mat4x4.hpp>
#include <stdexcept>
#include <utility>
#include <vector>

namespace apps {
namespace {

constexpr const char* kImGuiVertexShader = R"(#version 460 core
layout(location = 0) in vec2 a_pos;
layout(location = 1) in vec2 a_uv;
layout(location = 2) in vec4 a_color;

layout(std140, binding = 0) uniform ImGuiUBO {
    mat4 u_proj;
};

layout(location = 0) out vec2 v_uv;
layout(location = 1) out vec4 v_color;

void main() {
    v_uv        = a_uv;
    v_color     = a_color;
    gl_Position = u_proj * vec4(a_pos, 0.0, 1.0);
}
)";

constexpr const char* kImGuiFragmentShader = R"(#version 460 core
layout(location = 0) in vec2 v_uv;
layout(location = 1) in vec4 v_color;

layout(binding = 0) uniform sampler2D u_texture;

layout(location = 0) out vec4 o_color;

void main() {
    o_color = v_color * texture(u_texture, v_uv);
}
)";

struct alignas(16) ImGuiProjUBO {
    glm::mat4 projection{ 1.0f };
};

class RHIImGuiRenderer final : public ImGuiRenderer {
public:
    RHIImGuiRenderer(vulchovy::rhi::GraphicsAPI api, base::Window& window, vulchovy::rhi::Device& device)
        : api_(api), device_(device) {
        if (api == vulchovy::rhi::GraphicsAPI::OpenGL) {
            const auto gl_context = SDL_GL_GetCurrentContext();
            if (gl_context == nullptr || SDL_GL_GetCurrentWindow() != window.handle()) {
                throw std::logic_error("ImGuiRenderer requires the window's OpenGL context to be current");
            }
            if (!ImGui_ImplSDL3_InitForOpenGL(window.handle(), gl_context)) {
                throw std::runtime_error("Failed to initialize ImGui's SDL3 OpenGL platform backend");
            }
        } else {
            if (!ImGui_ImplSDL3_InitForOther(window.handle())) {
                throw std::runtime_error("Failed to initialize ImGui's SDL3 platform backend");
            }
        }
        sdl_initialized_ = true;

        try {
            init_rhi_resources();
        } catch (...) {
            ImGui_ImplSDL3_Shutdown();
            sdl_initialized_ = false;
            throw;
        }
    }

    ~RHIImGuiRenderer() override {
        if (sdl_initialized_) {
            ImGui::GetIO().Fonts->SetTexID(ImTextureID{ 0 });
            ImGui_ImplSDL3_Shutdown();
        }
    }

    void new_frame() override {
        ImGui_ImplSDL3_NewFrame();
    }

    void add_to_graph(vulchovy::render::fg::FrameGraph& graph,
                      vulchovy::render::fg::ImageHandle target_color,
                      std::span<const vulchovy::render::fg::ImageHandle> sampled_inputs,
                      ImDrawData* draw_data,
                      vulchovy::rhi::LoadOp load_op,
                      const glm::vec4& clear_color) override {
        if (!target_color) return;
        const bool has_draws = draw_data != nullptr && draw_data->TotalVtxCount > 0 && draw_data->CmdListsCount > 0;
        if (!has_draws && load_op == vulchovy::rhi::LoadOp::Load) return;

        struct PassData {
            ImDrawData* draw_data = nullptr;
        };

        std::vector<vulchovy::render::fg::ImageHandle> deps(sampled_inputs.begin(), sampled_inputs.end());
        graph.add_graphics_pass<PassData>("ImGuiPass",
            [target_color, deps = std::move(deps), draw_data, load_op, clear_color](
                vulchovy::render::fg::GraphicsBuilder& b, PassData& d) {
                d.draw_data = draw_data;
                for (const auto h : deps) {
                    if (h) b.read(h, vulchovy::rhi::ResourceUsage::FragmentShaderRead);
                }
                b.write_color(0, target_color, { .load = load_op, .clear = clear_color });
                b.set_side_effect(true);
            },
            [this](const PassData& d, const vulchovy::render::fg::Resources& res, vulchovy::render::RenderContext& ctx) {
                if (!d.draw_data || d.draw_data->TotalVtxCount <= 0 || d.draw_data->CmdListsCount <= 0) return;

                const int fb_width  = static_cast<int>(d.draw_data->DisplaySize.x * d.draw_data->FramebufferScale.x);
                const int fb_height = static_cast<int>(d.draw_data->DisplaySize.y * d.draw_data->FramebufferScale.y);
                if (fb_width <= 0 || fb_height <= 0) return;

                upload_geometry(ctx, d.draw_data);

                auto& cmd = ctx.commands();
                cmd.bind_pipeline(get_or_create_pipeline(res.attachment_formats()));

                const float L = d.draw_data->DisplayPos.x;
                const float R = d.draw_data->DisplayPos.x + d.draw_data->DisplaySize.x;
                const float T = d.draw_data->DisplayPos.y;
                const float B = d.draw_data->DisplayPos.y + d.draw_data->DisplaySize.y;
                ctx.push_uniform(0, ImGuiProjUBO{ glm::ortho(L, R, B, T) });

                cmd.bind_vertex_buffer(0, vertex_buffers_[buffer_slot_]);
                cmd.bind_index_buffer(index_buffers_[buffer_slot_],
                                      sizeof(ImDrawIdx) == 2 ? vulchovy::rhi::IndexType::Uint16
                                                             : vulchovy::rhi::IndexType::Uint32);
                buffer_slot_ = (buffer_slot_ + 1) % kFrameBufferSlots;

                const ImVec2 clip_off   = d.draw_data->DisplayPos;
                const ImVec2 clip_scale = d.draw_data->FramebufferScale;
                std::int32_t  global_vtx_offset = 0;
                std::uint32_t global_idx_offset = 0;

                for (int n = 0; n < d.draw_data->CmdListsCount; ++n) {
                    const ImDrawList* list = d.draw_data->CmdLists[n];
                    for (const ImDrawCmd& pcmd : list->CmdBuffer) {
                        if (pcmd.UserCallback != nullptr) {
                            if (pcmd.UserCallback != ImDrawCallback_ResetRenderState) {
                                pcmd.UserCallback(list, &pcmd);
                            }
                            continue;
                        }

                        const float clip_x0 = (pcmd.ClipRect.x - clip_off.x) * clip_scale.x;
                        const float clip_y0 = (pcmd.ClipRect.y - clip_off.y) * clip_scale.y;
                        const float clip_x1 = (pcmd.ClipRect.z - clip_off.x) * clip_scale.x;
                        const float clip_y1 = (pcmd.ClipRect.w - clip_off.y) * clip_scale.y;
                        if (clip_x1 <= clip_x0 || clip_y1 <= clip_y0) continue;

                        const int sx0 = std::max(0, static_cast<int>(clip_x0));
                        const int sx1 = std::min(fb_width, static_cast<int>(clip_x1));
                        const int sy0 = std::max(0, static_cast<int>(clip_y0));
                        const int sy1 = std::min(fb_height, static_cast<int>(clip_y1));
                        if (sx1 <= sx0 || sy1 <= sy0) continue;

                        const std::int32_t scissor_y =
                            texture_origin_bottom_left() ? (fb_height - sy1) : sy0;
                        cmd.set_scissor(sx0, scissor_y,
                                        static_cast<std::uint32_t>(sx1 - sx0),
                                        static_cast<std::uint32_t>(sy1 - sy0));

                        const auto* view = reinterpret_cast<const vulchovy::rhi::ImageView*>(
                            static_cast<std::uintptr_t>(pcmd.GetTexID()));
                        cmd.bind_sampled_image(0, view ? *view : *font_view_, *font_sampler_);

                        cmd.draw_indexed(pcmd.ElemCount,
                                         global_idx_offset + pcmd.IdxOffset,
                                         global_vtx_offset + static_cast<std::int32_t>(pcmd.VtxOffset));
                    }
                    global_vtx_offset += list->VtxBuffer.Size;
                    global_idx_offset += list->IdxBuffer.Size;
                }
            });
    }

    ImTextureRef texture_ref(const vulchovy::rhi::ImageView& view) override {
        return ImTextureRef{ static_cast<ImTextureID>(reinterpret_cast<std::uintptr_t>(&view)) };
    }

    bool texture_origin_bottom_left() const override {
        return api_ == vulchovy::rhi::GraphicsAPI::OpenGL;
    }

private:
    static constexpr std::size_t kFrameBufferSlots = 2;

    void init_rhi_resources() {
        using namespace vulchovy::rhi;

        pipeline_desc_.vertex_shader   = { kImGuiVertexShader };
        pipeline_desc_.fragment_shader = { kImGuiFragmentShader };
        pipeline_desc_.vertex_layout   = {
            .bindings   = { { 0, sizeof(ImDrawVert) } },
            .attributes = {
                { 0, 0, VertexFormat::Float32x2, offsetof(ImDrawVert, pos) },
                { 1, 0, VertexFormat::Float32x2, offsetof(ImDrawVert, uv) },
                { 2, 0, VertexFormat::UNorm8x4,  offsetof(ImDrawVert, col) },
            },
        };
        pipeline_desc_.cull_mode  = CullMode::None;
        pipeline_desc_.depth      = { .test = false, .write = false };
        pipeline_desc_.blend      = {
            .enabled   = true,
            .src_color = BlendFactor::SrcAlpha,
            .dst_color = BlendFactor::OneMinusSrcAlpha,
            .src_alpha = BlendFactor::One,
            .dst_alpha = BlendFactor::OneMinusSrcAlpha,
        };
        pipeline_desc_.debug_name = "ImGuiPass";

        unsigned char* pixels = nullptr;
        int width             = 0;
        int height            = 0;
        ImGui::GetIO().Fonts->GetTexDataAsRGBA32(&pixels, &width, &height);
        if (!pixels || width <= 0 || height <= 0) {
            throw std::runtime_error("Failed to build ImGui font atlas");
        }

        auto font_image = device_.create_image({
            .dimension  = ImageDimension::D2,
            .format     = ImageFormat::RGBA8UNorm,
            .extent     = { static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height), 1 },
            .usage      = ImageUsage::Sampled | ImageUsage::TransferDestination,
            .debug_name = "imgui_font_atlas",
        });
        const std::size_t byte_count = static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4u;
        device_.upload_image(*font_image, {
            .bytes = std::as_bytes(std::span{ pixels, byte_count }),
        });

        font_view_    = device_.create_default_image_view(std::move(font_image), ImageViewUsage::Sampled);
        font_sampler_ = device_.create_sampler({
            .min_filter = Filter::Linear,
            .mag_filter = Filter::Linear,
            .address_u  = AddressMode::ClampToEdge,
            .address_v  = AddressMode::ClampToEdge,
            .address_w  = AddressMode::ClampToEdge,
        });
        ImGui::GetIO().Fonts->SetTexID(static_cast<ImTextureID>(reinterpret_cast<std::uintptr_t>(font_view_.get())));
    }

    vulchovy::rhi::GraphicsPipeline& get_or_create_pipeline(const vulchovy::rhi::AttachmentFormats& formats) {
        for (const auto& [cached_formats, pipeline] : pipeline_cache_) {
            if (cached_formats == formats) return *pipeline;
        }
        auto desc               = pipeline_desc_;
        desc.attachment_formats = formats;
        auto pipeline           = device_.create_graphics_pipeline(desc);
        auto& ref               = *pipeline;
        pipeline_cache_.emplace_back(formats, std::move(pipeline));
        return ref;
    }

    void upload_geometry(vulchovy::render::RenderContext& ctx, const ImDrawData* draw_data) {
        const std::size_t vtx_bytes = static_cast<std::size_t>(draw_data->TotalVtxCount) * sizeof(ImDrawVert);
        const std::size_t idx_bytes = static_cast<std::size_t>(draw_data->TotalIdxCount) * sizeof(ImDrawIdx);

        auto& vb = vertex_buffers_[buffer_slot_];
        if (!vb || vb->desc().size_bytes < vtx_bytes) {
            if (vb) ctx.defer_release(std::move(vb));
            vb = device_.create_buffer({
                .size_bytes = std::max<std::size_t>(vtx_bytes, 64u * 1024u),
                .usage      = vulchovy::rhi::BufferUsage::Vertex,
                .memory     = vulchovy::rhi::BufferMemory::HostVisible,
            });
        }

        auto& ib = index_buffers_[buffer_slot_];
        if (!ib || ib->desc().size_bytes < idx_bytes) {
            if (ib) ctx.defer_release(std::move(ib));
            ib = device_.create_buffer({
                .size_bytes = std::max<std::size_t>(idx_bytes, 32u * 1024u),
                .usage      = vulchovy::rhi::BufferUsage::Index,
                .memory     = vulchovy::rhi::BufferMemory::HostVisible,
            });
        }

        std::byte* vtx_dst = vb->mapped().data();
        std::byte* idx_dst = ib->mapped().data();
        for (int n = 0; n < draw_data->CmdListsCount; ++n) {
            const ImDrawList* list      = draw_data->CmdLists[n];
            const std::size_t v_size    = static_cast<std::size_t>(list->VtxBuffer.Size) * sizeof(ImDrawVert);
            const std::size_t i_size    = static_cast<std::size_t>(list->IdxBuffer.Size) * sizeof(ImDrawIdx);
            if (v_size > 0) {
                std::memcpy(vtx_dst, list->VtxBuffer.Data, v_size);
                vtx_dst += v_size;
            }
            if (i_size > 0) {
                std::memcpy(idx_dst, list->IdxBuffer.Data, i_size);
                idx_dst += i_size;
            }
        }
    }

    vulchovy::rhi::GraphicsAPI    api_;
    vulchovy::rhi::Device&        device_;
    bool                          sdl_initialized_ = false;
    vulchovy::rhi::GraphicsPipelineDesc pipeline_desc_;
    std::vector<std::pair<vulchovy::rhi::AttachmentFormats, std::shared_ptr<vulchovy::rhi::GraphicsPipeline>>> pipeline_cache_;
    std::shared_ptr<vulchovy::rhi::ImageView> font_view_;
    std::shared_ptr<vulchovy::rhi::Sampler>   font_sampler_;
    std::array<std::shared_ptr<vulchovy::rhi::Buffer>, kFrameBufferSlots> vertex_buffers_;
    std::array<std::shared_ptr<vulchovy::rhi::Buffer>, kFrameBufferSlots> index_buffers_;
    std::size_t buffer_slot_ = 0;
};

} // namespace

std::unique_ptr<ImGuiRenderer> create_imgui_renderer(vulchovy::rhi::GraphicsAPI api, base::Window& window,
                                                     vulchovy::rhi::Device& device) {
    return std::make_unique<RHIImGuiRenderer>(api, window, device);
}

} // namespace apps
