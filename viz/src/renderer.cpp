#include "viz/renderer.hpp"
#include "window_impl.hpp"

#include "Buffer.h"
#include "PipelineState.h"
#include "Shader.h"
#include "ShaderResourceBinding.h"
#include "MapHelper.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <stdexcept>
#include <vector>

namespace viz {

namespace {

constexpr const char* g_ShaderSource = R"(
cbuffer CameraCB
{
    float4x4 g_ViewProj;
};

struct VSInput
{
    float3 Pos   : ATTRIB0;
    float4 Color : ATTRIB1;
};

struct PSInput
{
    float4 Pos   : SV_POSITION;
    float4 Color : COLOR0;
};

void VSMain(in VSInput VSIn, out PSInput PSIn)
{
    PSIn.Pos   = mul(g_ViewProj, float4(VSIn.Pos, 1.0));
    PSIn.Color = VSIn.Color;
}

float4 PSMain(in PSInput PSIn) : SV_Target
{
    return PSIn.Color;
}
)";

struct Vertex {
    float x, y, z;
    float r, g, b, a;
};

// Column-major 4x4 matrix
struct Mat4 {
    std::array<float, 16> m{};
};

Mat4 mul(const Mat4& a, const Mat4& b) {
    Mat4 out{};
    for (int col = 0; col < 4; ++col) {
        for (int row = 0; row < 4; ++row) {
            float sum = 0.0f;
            for (int k = 0; k < 4; ++k) {
                sum += a.m[static_cast<size_t>(k * 4 + row)] *
                       b.m[static_cast<size_t>(col * 4 + k)];
            }
            out.m[static_cast<size_t>(col * 4 + row)] = sum;
        }
    }
    return out;
}

Vec3 sub(Vec3 a, Vec3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }

Vec3 cross(Vec3 a, Vec3 b) {
    return {
        a.y * b.z - a.z * b.y,
        a.z * b.x - a.x * b.z,
        a.x * b.y - a.y * b.x
    };
}

float dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

Vec3 normalize(Vec3 v) {
    const float len = std::sqrt(dot(v, v));
    if (len <= 1e-6f) {
        return {0.0f, 0.0f, 1.0f};
    }
    return {v.x / len, v.y / len, v.z / len};
}

Mat4 make_ortho(float left, float right, float bottom, float top, float near_z, float far_z, bool is_gl) {
    Mat4 r{};
    r.m[0]  = 2.0f / (right - left);
    r.m[5]  = 2.0f / (top - bottom);
    r.m[12] = -(right + left) / (right - left);
    r.m[13] = -(top + bottom) / (top - bottom);
    r.m[15] = 1.0f;
    if (is_gl) {
        r.m[10] = -2.0f / (far_z - near_z);
        r.m[14] = -(far_z + near_z) / (far_z - near_z);
    } else {
        r.m[10] = -1.0f / (far_z - near_z);
        r.m[14] = -near_z / (far_z - near_z);
    }
    return r;
}

Mat4 make_perspective(float fov_deg, float aspect, float near_z, float far_z, bool is_gl) {
    const float rad = fov_deg * 0.017453292519943295f;
    const float f   = 1.0f / std::tan(rad * 0.5f);

    Mat4 r{};
    r.m[0]  = f / aspect;
    r.m[5]  = f;
    r.m[11] = -1.0f;
    if (is_gl) {
        r.m[10] = -(far_z + near_z) / (far_z - near_z);
        r.m[14] = -(2.0f * far_z * near_z) / (far_z - near_z);
    } else {
        r.m[10] = -far_z / (far_z - near_z);
        r.m[14] = -(far_z * near_z) / (far_z - near_z);
    }
    return r;
}

Mat4 make_look_at(Vec3 eye, Vec3 target, Vec3 world_up) {
    const Vec3 fwd   = normalize(sub(target, eye));
    const Vec3 right = normalize(cross(fwd, world_up));
    const Vec3 up    = cross(right, fwd);

    Mat4 r{};
    r.m[0]  = right.x;  r.m[4] = right.y;  r.m[8]  = right.z;  r.m[12] = -dot(right, eye);
    r.m[1]  = up.x;     r.m[5] = up.y;     r.m[9]  = up.z;     r.m[13] = -dot(up, eye);
    r.m[2]  = -fwd.x;   r.m[6] = -fwd.y;   r.m[10] = -fwd.z;   r.m[14] = dot(fwd, eye);
    r.m[15] = 1.0f;
    return r;
}

} // namespace

struct Renderer::Impl {
    Window& window;
    bool    is_gl   = false;
    bool    mode_3d = true;
    Mat4    view_proj{};

    Diligent::RefCntAutoPtr<Diligent::IBuffer>                camera_cb;
    Diligent::RefCntAutoPtr<Diligent::IBuffer>                vertex_buf;
    Diligent::Uint32                                          vb_capacity = 0;

    Diligent::RefCntAutoPtr<Diligent::IPipelineState>         pso_lines_3d;
    Diligent::RefCntAutoPtr<Diligent::IPipelineState>         pso_tris_3d;
    Diligent::RefCntAutoPtr<Diligent::IPipelineState>         pso_lines_2d;
    Diligent::RefCntAutoPtr<Diligent::IPipelineState>         pso_tris_2d;

    Diligent::RefCntAutoPtr<Diligent::IShaderResourceBinding> srb_lines_3d;
    Diligent::RefCntAutoPtr<Diligent::IShaderResourceBinding> srb_tris_3d;
    Diligent::RefCntAutoPtr<Diligent::IShaderResourceBinding> srb_lines_2d;
    Diligent::RefCntAutoPtr<Diligent::IShaderResourceBinding> srb_tris_2d;

    std::vector<Vertex> line_verts;
    std::vector<Vertex> tri_verts;

    explicit Impl(Window& win)
        : window(win) {
        auto* dev = window.m_impl->device.RawPtr();
        is_gl = dev->GetDeviceInfo().IsGLDevice();

        create_buffers();
        create_pipelines();

        // Default camera so drawing works immediately
        set_cam_3d(Camera3D{});
    }

    void create_buffers() {
        auto* dev = window.m_impl->device.RawPtr();

        Diligent::BufferDesc cb_desc;
        cb_desc.Name           = "Viz Camera CB";
        cb_desc.Size           = sizeof(Mat4);
        cb_desc.Usage          = Diligent::USAGE_DYNAMIC;
        cb_desc.BindFlags      = Diligent::BIND_UNIFORM_BUFFER;
        cb_desc.CPUAccessFlags = Diligent::CPU_ACCESS_WRITE;
        dev->CreateBuffer(cb_desc, nullptr, &camera_cb);

        ensure_vb_capacity(65536);
    }

    void ensure_vb_capacity(Diligent::Uint32 needed_verts) {
        if (needed_verts <= vb_capacity && vertex_buf) {
            return;
        }
        Diligent::Uint32 new_cap = vb_capacity == 0 ? 65536u : vb_capacity;
        while (new_cap < needed_verts) {
            new_cap *= 2u;
        }

        vertex_buf.Release();
        Diligent::BufferDesc vb_desc;
        vb_desc.Name           = "Viz Batch VB";
        vb_desc.Size           = static_cast<Diligent::Uint64>(new_cap) * sizeof(Vertex);
        vb_desc.Usage          = Diligent::USAGE_DYNAMIC;
        vb_desc.BindFlags      = Diligent::BIND_VERTEX_BUFFER;
        vb_desc.CPUAccessFlags = Diligent::CPU_ACCESS_WRITE;

        window.m_impl->device->CreateBuffer(vb_desc, nullptr, &vertex_buf);
        vb_capacity = new_cap;
    }

    void create_pipelines() {
        auto* dev = window.m_impl->device.RawPtr();
        const auto& sc_desc = window.m_impl->swap_chain->GetDesc();

        Diligent::ShaderCreateInfo vs_ci;
        vs_ci.Desc.Name                    = "Viz VS";
        vs_ci.Desc.ShaderType              = Diligent::SHADER_TYPE_VERTEX;
        vs_ci.Desc.UseCombinedTextureSamplers = true;
        vs_ci.EntryPoint                   = "VSMain";
        vs_ci.Source                       = g_ShaderSource;
        vs_ci.SourceLanguage               = Diligent::SHADER_SOURCE_LANGUAGE_HLSL;

        Diligent::RefCntAutoPtr<Diligent::IShader> vs;
        dev->CreateShader(vs_ci, &vs);

        Diligent::ShaderCreateInfo ps_ci;
        ps_ci.Desc.Name                    = "Viz PS";
        ps_ci.Desc.ShaderType              = Diligent::SHADER_TYPE_PIXEL;
        ps_ci.Desc.UseCombinedTextureSamplers = true;
        ps_ci.EntryPoint                   = "PSMain";
        ps_ci.Source                       = g_ShaderSource;
        ps_ci.SourceLanguage               = Diligent::SHADER_SOURCE_LANGUAGE_HLSL;

        Diligent::RefCntAutoPtr<Diligent::IShader> ps;
        dev->CreateShader(ps_ci, &ps);

        if (!vs || !ps) {
            throw std::runtime_error("Failed to compile Viz shaders");
        }

        Diligent::LayoutElement layout[] = {
            {0, 0, 3, Diligent::VT_FLOAT32, false},
            {1, 0, 4, Diligent::VT_FLOAT32, false}
        };

        auto build_pso = [&](const char* name,
                             Diligent::PRIMITIVE_TOPOLOGY topo,
                             bool depth_enable,
                             Diligent::RefCntAutoPtr<Diligent::IPipelineState>& out_pso,
                             Diligent::RefCntAutoPtr<Diligent::IShaderResourceBinding>& out_srb) {
            Diligent::GraphicsPipelineStateCreateInfo pso_ci;
            pso_ci.PSODesc.Name         = name;
            pso_ci.PSODesc.PipelineType = Diligent::PIPELINE_TYPE_GRAPHICS;
            pso_ci.pVS                  = vs;
            pso_ci.pPS                  = ps;

            auto& gp = pso_ci.GraphicsPipeline;
            gp.NumRenderTargets  = 1;
            gp.RTVFormats[0]     = sc_desc.ColorBufferFormat;
            gp.DSVFormat         = sc_desc.DepthBufferFormat;
            gp.PrimitiveTopology = topo;

            gp.InputLayout.LayoutElements = layout;
            gp.InputLayout.NumElements    = 2;

            gp.RasterizerDesc.CullMode = Diligent::CULL_MODE_NONE;
            gp.DepthStencilDesc.DepthEnable      = depth_enable;
            gp.DepthStencilDesc.DepthWriteEnable = depth_enable;
            gp.DepthStencilDesc.DepthFunc        = Diligent::COMPARISON_FUNC_LESS_EQUAL;

            auto& rt0 = gp.BlendDesc.RenderTargets[0];
            rt0.BlendEnable    = true;
            rt0.SrcBlend       = Diligent::BLEND_FACTOR_SRC_ALPHA;
            rt0.DestBlend      = Diligent::BLEND_FACTOR_INV_SRC_ALPHA;
            rt0.BlendOp        = Diligent::BLEND_OPERATION_ADD;
            rt0.SrcBlendAlpha  = Diligent::BLEND_FACTOR_ONE;
            rt0.DestBlendAlpha = Diligent::BLEND_FACTOR_INV_SRC_ALPHA;
            rt0.BlendOpAlpha   = Diligent::BLEND_OPERATION_ADD;

            pso_ci.PSODesc.ResourceLayout.DefaultVariableType =
                Diligent::SHADER_RESOURCE_VARIABLE_TYPE_STATIC;

            dev->CreateGraphicsPipelineState(pso_ci, &out_pso);
            if (!out_pso) {
                throw std::runtime_error(std::string("Failed to create PSO: ") + name);
            }

            if (auto* var = out_pso->GetStaticVariableByName(Diligent::SHADER_TYPE_VERTEX, "CameraCB")) {
                var->Set(camera_cb);
            }
            out_pso->CreateShaderResourceBinding(&out_srb, true);
        };

        build_pso("Viz Lines 3D", Diligent::PRIMITIVE_TOPOLOGY_LINE_LIST, true, pso_lines_3d, srb_lines_3d);
        build_pso("Viz Tris 3D", Diligent::PRIMITIVE_TOPOLOGY_TRIANGLE_LIST, true, pso_tris_3d, srb_tris_3d);
        build_pso("Viz Lines 2D", Diligent::PRIMITIVE_TOPOLOGY_LINE_LIST, false, pso_lines_2d, srb_lines_2d);
        build_pso("Viz Tris 2D", Diligent::PRIMITIVE_TOPOLOGY_TRIANGLE_LIST, false, pso_tris_2d, srb_tris_2d);
    }

    void set_cam_3d(const Camera3D& cam) {
        mode_3d = true;
        const float cp = std::cos(cam.pitch);
        const Vec3 eye{
            cam.target.x + cam.distance * cp * std::sin(cam.yaw),
            cam.target.y + cam.distance * std::sin(cam.pitch),
            cam.target.z + cam.distance * cp * std::cos(cam.yaw)
        };
        const Mat4 view = make_look_at(eye, cam.target, {0.0f, 1.0f, 0.0f});
        const Mat4 proj = make_perspective(cam.fov_deg, window.aspect(), cam.near_z, cam.far_z, is_gl);
        view_proj = mul(proj, view);
    }

    void set_cam_2d(const Camera2D& cam) {
        mode_3d = false;
        const float half_h = cam.view_height * 0.5f;
        const float half_w = half_h * window.aspect();
        view_proj = make_ortho(
            cam.center.x - half_w,
            cam.center.x + half_w,
            cam.center.y - half_h,
            cam.center.y + half_h,
            -100.0f,
            100.0f,
            is_gl
        );
    }

    void flush() {
        if (!window.m_impl->frame_active) {
            line_verts.clear();
            tri_verts.clear();
            return;
        }

        const size_t total_verts = tri_verts.size() + line_verts.size();
        if (total_verts == 0) {
            return;
        }

        auto* ctx = window.m_impl->context.RawPtr();

        {
            Diligent::MapHelper<Mat4> cb_data(
                ctx, camera_cb, Diligent::MAP_WRITE, Diligent::MAP_FLAG_DISCARD
            );
            *cb_data = view_proj;
        }

        ensure_vb_capacity(static_cast<Diligent::Uint32>(total_verts));

        {
            Diligent::MapHelper<Vertex> vb_data(
                ctx, vertex_buf, Diligent::MAP_WRITE, Diligent::MAP_FLAG_DISCARD
            );
            Vertex* dst = vb_data;
            if (!tri_verts.empty()) {
                std::memcpy(dst, tri_verts.data(), tri_verts.size() * sizeof(Vertex));
                dst += tri_verts.size();
            }
            if (!line_verts.empty()) {
                std::memcpy(dst, line_verts.data(), line_verts.size() * sizeof(Vertex));
            }
        }

        Diligent::IBuffer* p_vbs[]  = {vertex_buf};
        Diligent::Uint64   offsets[] = {0};
        ctx->SetVertexBuffers(
            0, 1, p_vbs, offsets,
            Diligent::RESOURCE_STATE_TRANSITION_MODE_TRANSITION,
            Diligent::SET_VERTEX_BUFFERS_FLAG_RESET
        );

        Diligent::Uint32 vert_offset = 0;

        if (!tri_verts.empty()) {
            const auto count = static_cast<Diligent::Uint32>(tri_verts.size());
            ctx->SetPipelineState(mode_3d ? pso_tris_3d : pso_tris_2d);
            ctx->CommitShaderResources(
                mode_3d ? srb_tris_3d : srb_tris_2d,
                Diligent::RESOURCE_STATE_TRANSITION_MODE_TRANSITION
            );
            ctx->Draw({count, Diligent::DRAW_FLAG_VERIFY_ALL, 1, vert_offset});
            vert_offset += count;
        }

        if (!line_verts.empty()) {
            const auto count = static_cast<Diligent::Uint32>(line_verts.size());
            ctx->SetPipelineState(mode_3d ? pso_lines_3d : pso_lines_2d);
            ctx->CommitShaderResources(
                mode_3d ? srb_lines_3d : srb_lines_2d,
                Diligent::RESOURCE_STATE_TRANSITION_MODE_TRANSITION
            );
            ctx->Draw({count, Diligent::DRAW_FLAG_VERIFY_ALL, 1, vert_offset});
        }

        tri_verts.clear();
        line_verts.clear();
    }
};

Renderer::Renderer(Window& window)
    : m_impl(std::make_unique<Impl>(window)) {}

Renderer::~Renderer() = default;
Renderer::Renderer(Renderer&&) noexcept = default;
Renderer& Renderer::operator=(Renderer&&) noexcept = default;

void Renderer::set_camera(const Camera3D& cam) {
    flush();
    m_impl->set_cam_3d(cam);
}

void Renderer::set_camera(const Camera2D& cam) {
    flush();
    m_impl->set_cam_2d(cam);
}

void Renderer::line_2d(Vec2 a, Vec2 b, const Color& color) {
    line_3d({a.x, a.y, 0.0f}, {b.x, b.y, 0.0f}, color);
}

void Renderer::rect_2d(Vec2 min_pt, Vec2 max_pt, const Color& color, bool filled) {
    if (filled) {
        const Vec3 bl{min_pt.x, min_pt.y, 0.0f};
        const Vec3 br{max_pt.x, min_pt.y, 0.0f};
        const Vec3 tr{max_pt.x, max_pt.y, 0.0f};
        const Vec3 tl{min_pt.x, max_pt.y, 0.0f};
        triangle_3d(bl, br, tr, color);
        triangle_3d(bl, tr, tl, color);
    } else {
        line_2d({min_pt.x, min_pt.y}, {max_pt.x, min_pt.y}, color);
        line_2d({max_pt.x, min_pt.y}, {max_pt.x, max_pt.y}, color);
        line_2d({max_pt.x, max_pt.y}, {min_pt.x, max_pt.y}, color);
        line_2d({min_pt.x, max_pt.y}, {min_pt.x, min_pt.y}, color);
    }
}

void Renderer::circle_2d(Vec2 center, float radius, const Color& color, bool filled, int segments) {
    const int segs = std::max(segments, 6);
    const float two_pi = 6.283185307179586f;
    for (int i = 0; i < segs; ++i) {
        const float a0 = two_pi * static_cast<float>(i) / static_cast<float>(segs);
        const float a1 = two_pi * static_cast<float>(i + 1) / static_cast<float>(segs);
        const Vec2 p0{center.x + radius * std::cos(a0), center.y + radius * std::sin(a0)};
        const Vec2 p1{center.x + radius * std::cos(a1), center.y + radius * std::sin(a1)};
        if (filled) {
            triangle_3d({center.x, center.y, 0.0f}, {p0.x, p0.y, 0.0f}, {p1.x, p1.y, 0.0f}, color);
        } else {
            line_2d(p0, p1, color);
        }
    }
}

void Renderer::grid_2d(float half_extent, float step, const Color& color) {
    if (step <= 0.0f) {
        return;
    }
    for (float x = -half_extent; x <= half_extent + step * 0.01f; x += step) {
        line_2d({x, -half_extent}, {x, half_extent}, color);
    }
    for (float y = -half_extent; y <= half_extent + step * 0.01f; y += step) {
        line_2d({-half_extent, y}, {half_extent, y}, color);
    }
}

void Renderer::line_3d(Vec3 a, Vec3 b, const Color& color) {
    m_impl->line_verts.push_back({a.x, a.y, a.z, color.r, color.g, color.b, color.a});
    m_impl->line_verts.push_back({b.x, b.y, b.z, color.r, color.g, color.b, color.a});
}

void Renderer::triangle_3d(Vec3 a, Vec3 b, Vec3 c, const Color& color) {
    m_impl->tri_verts.push_back({a.x, a.y, a.z, color.r, color.g, color.b, color.a});
    m_impl->tri_verts.push_back({b.x, b.y, b.z, color.r, color.g, color.b, color.a});
    m_impl->tri_verts.push_back({c.x, c.y, c.z, color.r, color.g, color.b, color.a});
}

void Renderer::box_3d(Vec3 center, Vec3 size, const Color& color, bool filled) {
    const float hx = size.x * 0.5f;
    const float hy = size.y * 0.5f;
    const float hz = size.z * 0.5f;

    const Vec3 p[8] = {
        {center.x - hx, center.y - hy, center.z - hz},
        {center.x + hx, center.y - hy, center.z - hz},
        {center.x + hx, center.y + hy, center.z - hz},
        {center.x - hx, center.y + hy, center.z - hz},
        {center.x - hx, center.y - hy, center.z + hz},
        {center.x + hx, center.y - hy, center.z + hz},
        {center.x + hx, center.y + hy, center.z + hz},
        {center.x - hx, center.y + hy, center.z + hz},
    };

    if (filled) {
        auto quad = [&](int i0, int i1, int i2, int i3) {
            triangle_3d(p[i0], p[i1], p[i2], color);
            triangle_3d(p[i0], p[i2], p[i3], color);
        };
        quad(0, 1, 2, 3); // -Z
        quad(4, 5, 6, 7); // +Z
        quad(0, 4, 7, 3); // -X
        quad(1, 5, 6, 2); // +X
        quad(0, 1, 5, 4); // -Y
        quad(3, 2, 6, 7); // +Y
    } else {
        line_3d(p[0], p[1], color); line_3d(p[1], p[2], color);
        line_3d(p[2], p[3], color); line_3d(p[3], p[0], color);
        line_3d(p[4], p[5], color); line_3d(p[5], p[6], color);
        line_3d(p[6], p[7], color); line_3d(p[7], p[4], color);
        line_3d(p[0], p[4], color); line_3d(p[1], p[5], color);
        line_3d(p[2], p[6], color); line_3d(p[3], p[7], color);
    }
}

void Renderer::grid_3d(float half_extent, float step, const Color& color) {
    if (step <= 0.0f) {
        return;
    }
    for (float x = -half_extent; x <= half_extent + step * 0.01f; x += step) {
        line_3d({x, 0.0f, -half_extent}, {x, 0.0f, half_extent}, color);
    }
    for (float z = -half_extent; z <= half_extent + step * 0.01f; z += step) {
        line_3d({-half_extent, 0.0f, z}, {half_extent, 0.0f, z}, color);
    }
}

void Renderer::axes_3d(float length) {
    line_3d({0.0f, 0.0f, 0.0f}, {length, 0.0f, 0.0f}, {0.9f, 0.2f, 0.2f, 1.0f});
    line_3d({0.0f, 0.0f, 0.0f}, {0.0f, length, 0.0f}, {0.2f, 0.9f, 0.2f, 1.0f});
    line_3d({0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, length}, {0.2f, 0.4f, 0.95f, 1.0f});
}

void Renderer::flush() {
    m_impl->flush();
}

} // namespace viz
