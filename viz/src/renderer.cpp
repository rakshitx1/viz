#include "viz/renderer.hpp"
#include "window_impl.hpp"

#include "Buffer.h"
#include "MapHelper.hpp"
#include "PipelineState.h"
#include "Shader.h"
#include "ShaderResourceBinding.h"
#include "Texture.h"
#include "imgui.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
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
    float3 Pos    : ATTRIB0;
    float3 Normal : ATTRIB1;
    float4 Color  : ATTRIB2;
};

struct PSInput
{
    float4 Pos    : SV_POSITION;
    float3 Normal : TEXCOORD0;
    float4 Color  : COLOR0;
};

void VSMain(in VSInput VSIn, out PSInput PSIn)
{
    PSIn.Pos    = mul(g_ViewProj, float4(VSIn.Pos, 1.0));
    PSIn.Normal = VSIn.Normal;
    PSIn.Color  = VSIn.Color;
}

float4 PSMainUnlit(in PSInput PSIn) : SV_Target
{
    return PSIn.Color;
}

float4 PSMainLit(in PSInput PSIn) : SV_Target
{
    float3 N = normalize(PSIn.Normal);
    float3 L = normalize(float3(0.45, 0.85, 0.35));
    float diff = max(dot(N, L), 0.0);
    float hemi = 0.38 + 0.14 * N.y;
    float3 rgb = PSIn.Color.rgb * (hemi + 0.62 * diff);
    return float4(rgb, PSIn.Color.a);
}
)";

constexpr const char* g_TexShaderSource = R"(
cbuffer CameraCB
{
    float4x4 g_ViewProj;
};

Texture2D    g_Texture;
SamplerState g_Texture_sampler;

struct VSInput
{
    float3 Pos   : ATTRIB0;
    float2 UV    : ATTRIB1;
    float4 Color : ATTRIB2;
};

struct PSInput
{
    float4 Pos   : SV_POSITION;
    float2 UV    : TEXCOORD0;
    float4 Color : COLOR0;
};

void TexVSMain(in VSInput VSIn, out PSInput PSIn)
{
    PSIn.Pos   = mul(g_ViewProj, float4(VSIn.Pos, 1.0));
    PSIn.UV    = VSIn.UV;
    PSIn.Color = VSIn.Color;
}

float4 TexPSMain(in PSInput PSIn) : SV_Target
{
    return g_Texture.Sample(g_Texture_sampler, PSIn.UV) * PSIn.Color;
}
)";

struct Vertex {
    float x, y, z;
    float nx, ny, nz;
    float r, g, b, a;
};

struct TexVertex {
    float x, y, z;
    float u, v;
    float r, g, b, a;
};

struct LabelCmd {
    float x;
    float y;
    std::size_t offset;
    std::size_t len;
    Color color;
};

struct Mat4 {
    std::array<float, 16> m{};
};

Mat4 mul(const Mat4& a, const Mat4& b) {
    Mat4 out{};
    for (int col = 0; col < 4; ++col) {
        for (int row = 0; row < 4; ++row) {
            float sum = 0.0f;
            for (int k = 0; k < 4; ++k) {
                sum += a.m[static_cast<std::size_t>(k * 4 + row)] * b.m[static_cast<std::size_t>(col * 4 + k)];
            }
            out.m[static_cast<std::size_t>(col * 4 + row)] = sum;
        }
    }
    return out;
}

Vec3 add(Vec3 a, Vec3 b) {
    return {a.x + b.x, a.y + b.y, a.z + b.z};
}
Vec3 sub(Vec3 a, Vec3 b) {
    return {a.x - b.x, a.y - b.y, a.z - b.z};
}
Vec3 scale(Vec3 v, float s) {
    return {v.x * s, v.y * s, v.z * s};
}

Vec3 cross(Vec3 a, Vec3 b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

float dot(Vec3 a, Vec3 b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

Vec3 normalize(Vec3 v) {
    const float len = std::sqrt(dot(v, v));
    if (len <= 1e-6f) {
        return {0.0f, 1.0f, 0.0f};
    }
    return {v.x / len, v.y / len, v.z / len};
}

Vec3 rotate_euler(Vec3 v, Vec3 e) {
    const float cx = std::cos(e.x);
    const float sx = std::sin(e.x);
    const Vec3 vx{v.x, v.y * cx - v.z * sx, v.y * sx + v.z * cx};

    const float cy = std::cos(e.y);
    const float sy = std::sin(e.y);
    const Vec3 vy{vx.x * cy + vx.z * sy, vx.y, -vx.x * sy + vx.z * cy};

    const float cz = std::cos(e.z);
    const float sz = std::sin(e.z);
    return {vy.x * cz - vy.y * sz, vy.x * sz + vy.y * cz, vy.z};
}

Mat4 make_ortho(float left, float right, float bottom, float top, float near_z, float far_z, bool is_gl) {
    Mat4 r{};
    r.m[0] = 2.0f / (right - left);
    r.m[5] = 2.0f / (top - bottom);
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
    const float f = 1.0f / std::tan(rad * 0.5f);

    Mat4 r{};
    r.m[0] = f / aspect;
    r.m[5] = f;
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
    const Vec3 fwd = normalize(sub(target, eye));
    const Vec3 right = normalize(cross(fwd, world_up));
    const Vec3 up = cross(right, fwd);

    Mat4 r{};
    r.m[0] = right.x;
    r.m[4] = right.y;
    r.m[8] = right.z;
    r.m[12] = -dot(right, eye);
    r.m[1] = up.x;
    r.m[5] = up.y;
    r.m[9] = up.z;
    r.m[13] = -dot(up, eye);
    r.m[2] = -fwd.x;
    r.m[6] = -fwd.y;
    r.m[10] = -fwd.z;
    r.m[14] = dot(fwd, eye);
    r.m[15] = 1.0f;
    return r;
}

Vec2 catmull_rom_eval(Vec2 p0, Vec2 p1, Vec2 p2, Vec2 p3, float t) {
    const float t2 = t * t;
    const float t3 = t2 * t;
    return {
        0.5f * ((2.0f * p1.x) + (-p0.x + p2.x) * t + (2.0f * p0.x - 5.0f * p1.x + 4.0f * p2.x - p3.x) * t2 + (-p0.x + 3.0f * p1.x - 3.0f * p2.x + p3.x) * t3),
        0.5f * ((2.0f * p1.y) + (-p0.y + p2.y) * t + (2.0f * p0.y - 5.0f * p1.y + 4.0f * p2.y - p3.y) * t2 + (-p0.y + 3.0f * p1.y - 3.0f * p2.y + p3.y) * t3),
    };
}

Vec3 catmull_rom_eval(Vec3 p0, Vec3 p1, Vec3 p2, Vec3 p3, float t) {
    const float t2 = t * t;
    const float t3 = t2 * t;
    return {
        0.5f * ((2.0f * p1.x) + (-p0.x + p2.x) * t + (2.0f * p0.x - 5.0f * p1.x + 4.0f * p2.x - p3.x) * t2 + (-p0.x + 3.0f * p1.x - 3.0f * p2.x + p3.x) * t3),
        0.5f * ((2.0f * p1.y) + (-p0.y + p2.y) * t + (2.0f * p0.y - 5.0f * p1.y + 4.0f * p2.y - p3.y) * t2 + (-p0.y + 3.0f * p1.y - 3.0f * p2.y + p3.y) * t3),
        0.5f * ((2.0f * p1.z) + (-p0.z + p2.z) * t + (2.0f * p0.z - 5.0f * p1.z + 4.0f * p2.z - p3.z) * t2 + (-p0.z + 3.0f * p1.z - 3.0f * p2.z + p3.z) * t3),
    };
}

Color lerp_stops(const Color* stops, int count, float t) {
    const float u = std::clamp(t, 0.0f, 1.0f);
    const float scaled = u * static_cast<float>(count - 1);
    const int idx = std::min(static_cast<int>(scaled), count - 2);
    const float frac = scaled - static_cast<float>(idx);
    const Color& c0 = stops[idx];
    const Color& c1 = stops[idx + 1];
    return {
        c0.r + (c1.r - c0.r) * frac,
        c0.g + (c1.g - c0.g) * frac,
        c0.b + (c1.b - c0.b) * frac,
        1.0f,
    };
}

float nice_num(float range, bool round_val) {
    if (range <= 1e-12f) {
        return 1.0f;
    }
    const float exp_v = std::floor(std::log10(range));
    const float f = range / std::pow(10.0f, exp_v);
    float nf = 1.0f;
    if (round_val) {
        if (f < 1.5f) {
            nf = 1.0f;
        } else if (f < 3.0f) {
            nf = 2.0f;
        } else if (f < 7.0f) {
            nf = 5.0f;
        } else {
            nf = 10.0f;
        }
    } else {
        if (f <= 1.0f) {
            nf = 1.0f;
        } else if (f <= 2.0f) {
            nf = 2.0f;
        } else if (f <= 5.0f) {
            nf = 5.0f;
        } else {
            nf = 10.0f;
        }
    }
    return nf * std::pow(10.0f, exp_v);
}

void format_tick(char* buf, std::size_t cap, float v) {
    const float cleaned = std::abs(v) < 1e-6f ? 0.0f : v;
    std::snprintf(buf, cap, "%.4g", static_cast<double>(cleaned));
}

} // namespace

Color colormap_sample(Colormap map, float t) {
    const float u = std::clamp(t, 0.0f, 1.0f);
    switch (map) {
    case Colormap::Grayscale:
        return {u, u, u, 1.0f};
    case Colormap::Viridis: {
        static constexpr Color kStops[7] = {
            {0.267f, 0.005f, 0.329f, 1.0f}, {0.282f, 0.141f, 0.458f, 1.0f}, {0.207f, 0.372f, 0.553f, 1.0f}, {0.129f, 0.567f, 0.551f, 1.0f},
            {0.208f, 0.719f, 0.473f, 1.0f}, {0.565f, 0.843f, 0.263f, 1.0f}, {0.993f, 0.906f, 0.144f, 1.0f},
        };
        return lerp_stops(kStops, 7, u);
    }
    case Colormap::Plasma: {
        static constexpr Color kStops[7] = {
            {0.050f, 0.030f, 0.528f, 1.0f}, {0.328f, 0.007f, 0.640f, 1.0f}, {0.546f, 0.038f, 0.647f, 1.0f}, {0.723f, 0.197f, 0.538f, 1.0f},
            {0.859f, 0.361f, 0.407f, 1.0f}, {0.957f, 0.533f, 0.286f, 1.0f}, {0.940f, 0.975f, 0.131f, 1.0f},
        };
        return lerp_stops(kStops, 7, u);
    }
    case Colormap::Magma: {
        static constexpr Color kStops[7] = {
            {0.001f, 0.000f, 0.014f, 1.0f}, {0.129f, 0.068f, 0.282f, 1.0f}, {0.317f, 0.072f, 0.485f, 1.0f}, {0.513f, 0.148f, 0.508f, 1.0f},
            {0.716f, 0.215f, 0.475f, 1.0f}, {0.945f, 0.378f, 0.365f, 1.0f}, {0.987f, 0.991f, 0.749f, 1.0f},
        };
        return lerp_stops(kStops, 7, u);
    }
    case Colormap::Turbo: {
        static constexpr Color kStops[8] = {
            {0.190f, 0.072f, 0.232f, 1.0f}, {0.275f, 0.380f, 0.840f, 1.0f}, {0.158f, 0.735f, 0.923f, 1.0f}, {0.195f, 0.948f, 0.594f, 1.0f},
            {0.644f, 0.989f, 0.234f, 1.0f}, {0.984f, 0.727f, 0.220f, 1.0f}, {0.903f, 0.283f, 0.044f, 1.0f}, {0.480f, 0.016f, 0.012f, 1.0f},
        };
        return lerp_stops(kStops, 8, u);
    }
    case Colormap::Classic:
    default: {
        static constexpr Color kStops[5] = {
            {0.12f, 0.16f, 0.45f, 1.0f}, {0.13f, 0.56f, 0.75f, 1.0f}, {0.20f, 0.78f, 0.45f, 1.0f}, {0.95f, 0.80f, 0.22f, 1.0f}, {0.92f, 0.24f, 0.20f, 1.0f},
        };
        return lerp_stops(kStops, 5, u);
    }
    }
}

struct Texture::Impl {
    Window* window = nullptr;
    int width = 0;
    int height = 0;
    TextureFilter filter = TextureFilter::Linear;
    Diligent::RefCntAutoPtr<Diligent::ITexture> tex;
    Diligent::ITextureView* srv = nullptr;

    void create_and_upload(Window& win, int w, int h, const std::uint8_t* rgba, TextureFilter filt) {
        window = &win;
        width = w;
        height = h;
        filter = filt;

        Diligent::TextureDesc td;
        td.Name = "Viz Texture2D";
        td.Type = Diligent::RESOURCE_DIM_TEX_2D;
        td.Width = static_cast<Diligent::Uint32>(w);
        td.Height = static_cast<Diligent::Uint32>(h);
        td.MipLevels = 1;
        td.Format = Diligent::TEX_FORMAT_RGBA8_UNORM;
        td.Usage = Diligent::USAGE_DEFAULT;
        td.BindFlags = Diligent::BIND_SHADER_RESOURCE;

        Diligent::TextureSubResData subres;
        subres.pData = rgba;
        subres.Stride = static_cast<Diligent::Uint64>(w) * 4u;

        Diligent::TextureData init_data;
        init_data.pSubResources = &subres;
        init_data.NumSubresources = 1;
        win.m_impl->device->CreateTexture(td, rgba ? &init_data : nullptr, &tex);
        if (!tex) {
            throw std::runtime_error("Failed to create Viz Texture2D");
        }
        srv = tex->GetDefaultView(Diligent::TEXTURE_VIEW_SHADER_RESOURCE);
    }
};

Texture::Texture() = default;

Texture::Texture(Window& window, int width, int height, const std::uint8_t* rgba_pixels, TextureFilter filter) : m_impl(std::make_unique<Impl>()) {
    if (width <= 0 || height <= 0) {
        throw std::invalid_argument("Texture dimensions must be positive");
    }
    m_impl->create_and_upload(window, width, height, rgba_pixels, filter);
}

Texture::~Texture() = default;
Texture::Texture(Texture&&) noexcept = default;
Texture& Texture::operator=(Texture&&) noexcept = default;

void Texture::update(const std::uint8_t* rgba_pixels) {
    if (!m_impl || !m_impl->tex || !m_impl->window || !rgba_pixels) {
        return;
    }
    Diligent::Box box;
    box.MinX = 0u;
    box.MaxX = static_cast<Diligent::Uint32>(m_impl->width);
    box.MinY = 0u;
    box.MaxY = static_cast<Diligent::Uint32>(m_impl->height);

    Diligent::TextureSubResData subres;
    subres.pData = rgba_pixels;
    subres.Stride = static_cast<Diligent::Uint64>(m_impl->width) * 4u;
    m_impl->window->m_impl->context->UpdateTexture(m_impl->tex, 0, 0, box, subres, Diligent::RESOURCE_STATE_TRANSITION_MODE_TRANSITION, Diligent::RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
}

int Texture::width() const {
    return m_impl ? m_impl->width : 0;
}
int Texture::height() const {
    return m_impl ? m_impl->height : 0;
}
TextureFilter Texture::filter() const {
    return m_impl ? m_impl->filter : TextureFilter::Linear;
}
bool Texture::valid() const {
    return m_impl && m_impl->tex != nullptr && m_impl->srv != nullptr;
}

struct Renderer::Impl {
    struct RetiredBuffer {
        Diligent::RefCntAutoPtr<Diligent::IBuffer> buf;
        std::uint64_t retire_frame = 0;
    };

    struct RetiredTexture {
        Diligent::RefCntAutoPtr<Diligent::ITexture> tex;
        std::uint64_t retire_frame = 0;
    };

    struct TexQuadCmd {
        TexVertex v[6];
        Diligent::RefCntAutoPtr<Diligent::ITexture> tex;
        Diligent::ITextureView* srv = nullptr;
        TextureFilter filter = TextureFilter::Linear;
    };

    struct AlphaTri {
        Vertex v[3];
        float dist2 = 0.0f;
    };

    struct AlphaLine {
        Vertex v[2];
        float dist2 = 0.0f;
    };

    Window& window;
    bool is_gl = false;
    bool mode_3d = true;
    Vec3 cam_eye{0.0f, 0.0f, 12.0f};
    Mat4 view_proj{};

    Diligent::RefCntAutoPtr<Diligent::IBuffer> camera_cb;
    Diligent::RefCntAutoPtr<Diligent::IBuffer> vertex_buf;
    std::size_t vb_capacity_bytes = 0;
    std::vector<RetiredBuffer> retired_vbs;
    std::vector<RetiredTexture> retired_textures;

    // Textured 2D PSOs
    Diligent::RefCntAutoPtr<Diligent::IPipelineState> pso_tex_linear_2d;
    Diligent::RefCntAutoPtr<Diligent::IPipelineState> pso_tex_nearest_2d;
    Diligent::RefCntAutoPtr<Diligent::IShaderResourceBinding> srb_tex_linear_2d;
    Diligent::RefCntAutoPtr<Diligent::IShaderResourceBinding> srb_tex_nearest_2d;

    std::vector<TexQuadCmd> tex_quads;
    std::vector<std::unique_ptr<Texture>> tex_pool;
    std::size_t tex_pool_cursor = 0;
    std::uint64_t tex_pool_frame = ~std::uint64_t{0};
    std::vector<std::uint8_t> imshow_rgba_scratch;

    // 3D Opaque PSOs (DepthWriteEnable = true, BlendEnable = false)
    Diligent::RefCntAutoPtr<Diligent::IPipelineState> pso_lines_3d;
    Diligent::RefCntAutoPtr<Diligent::IPipelineState> pso_tris_3d;
    Diligent::RefCntAutoPtr<Diligent::IPipelineState> pso_lit_3d;
    // 3D Translucent PSOs (DepthWriteEnable = false, BlendEnable = true)
    Diligent::RefCntAutoPtr<Diligent::IPipelineState> pso_lines_3d_alpha;
    Diligent::RefCntAutoPtr<Diligent::IPipelineState> pso_tris_3d_alpha;
    Diligent::RefCntAutoPtr<Diligent::IPipelineState> pso_lit_3d_alpha;
    // 2D PSOs (DepthEnable = false, BlendEnable = true)
    Diligent::RefCntAutoPtr<Diligent::IPipelineState> pso_lines_2d;
    Diligent::RefCntAutoPtr<Diligent::IPipelineState> pso_tris_2d;

    Diligent::RefCntAutoPtr<Diligent::IShaderResourceBinding> srb_lines_3d;
    Diligent::RefCntAutoPtr<Diligent::IShaderResourceBinding> srb_tris_3d;
    Diligent::RefCntAutoPtr<Diligent::IShaderResourceBinding> srb_lit_3d;
    Diligent::RefCntAutoPtr<Diligent::IShaderResourceBinding> srb_lines_3d_alpha;
    Diligent::RefCntAutoPtr<Diligent::IShaderResourceBinding> srb_tris_3d_alpha;
    Diligent::RefCntAutoPtr<Diligent::IShaderResourceBinding> srb_lit_3d_alpha;
    Diligent::RefCntAutoPtr<Diligent::IShaderResourceBinding> srb_lines_2d;
    Diligent::RefCntAutoPtr<Diligent::IShaderResourceBinding> srb_tris_2d;

    std::vector<Vertex> line_verts;
    std::vector<Vertex> tri_verts;
    std::vector<Vertex> lit_verts;
    std::vector<AlphaLine> line_alpha_list;
    std::vector<AlphaTri> tri_alpha_list;
    std::vector<AlphaTri> lit_alpha_list;
    std::vector<LabelCmd> labels;
    std::vector<char> label_chars;

    // Reusable per-call scratch buffers (avoids per-frame heap allocations)
    std::vector<Vec2> scratch_pts_2d;
    std::vector<Vec3> scratch_pts_3d;
    std::vector<float> scratch_ramp;
    std::vector<Vec2> scratch_poly_clean;
    std::vector<Vec2> scratch_poly_dir;
    std::vector<Vec2> scratch_poly_norm;
    std::vector<float> scratch_poly_len;
    std::vector<Vec2> scratch_poly_lin;
    std::vector<Vec2> scratch_poly_rin;
    std::vector<Vec2> scratch_poly_lout;
    std::vector<Vec2> scratch_poly_rout;

    explicit Impl(Window& win) : window(win) {
        auto* dev = window.m_impl->device.RawPtr();
        is_gl = dev->GetDeviceInfo().IsGLDevice();

        create_buffers();
        create_pipelines();
        set_cam_3d(Camera3D{});
    }

    ~Impl() {
        if (window.m_impl->context) {
            window.m_impl->context->WaitForIdle();
        }
        tex_quads.clear();
        retired_textures.clear();
        tex_pool.clear();
        retired_vbs.clear();
        vertex_buf.Release();
        camera_cb.Release();
    }

    void create_buffers() {
        auto* dev = window.m_impl->device.RawPtr();

        Diligent::BufferDesc cb_desc;
        cb_desc.Name = "Viz Camera CB";
        cb_desc.Size = sizeof(Mat4);
        cb_desc.Usage = Diligent::USAGE_DYNAMIC;
        cb_desc.BindFlags = Diligent::BIND_UNIFORM_BUFFER;
        cb_desc.CPUAccessFlags = Diligent::CPU_ACCESS_WRITE;
        dev->CreateBuffer(cb_desc, nullptr, &camera_cb);

        ensure_vb_capacity_bytes(65536u * sizeof(Vertex));
    }

    void prune_retired_vbs() {
        const std::uint64_t cur = window.m_impl->frame_index;
        retired_vbs.erase(std::remove_if(retired_vbs.begin(), retired_vbs.end(), [cur](const RetiredBuffer& r) { return cur - r.retire_frame >= 4u; }), retired_vbs.end());
        retired_textures.erase(std::remove_if(retired_textures.begin(), retired_textures.end(), [cur](const RetiredTexture& r) { return cur - r.retire_frame >= 4u; }), retired_textures.end());
    }

    void ensure_vb_capacity_bytes(std::size_t needed_bytes) {
        if (needed_bytes <= vb_capacity_bytes && vertex_buf) {
            return;
        }
        std::size_t new_cap = vb_capacity_bytes == 0 ? (65536u * sizeof(Vertex)) : vb_capacity_bytes;
        while (new_cap < needed_bytes) {
            new_cap *= 2u;
        }

        if (vertex_buf) {
            retired_vbs.push_back({std::move(vertex_buf), window.m_impl->frame_index});
        }
        Diligent::BufferDesc vb_desc;
        vb_desc.Name = "Viz Batch VB";
        vb_desc.Size = static_cast<Diligent::Uint64>(new_cap);
        vb_desc.Usage = Diligent::USAGE_DYNAMIC;
        vb_desc.BindFlags = Diligent::BIND_VERTEX_BUFFER;
        vb_desc.CPUAccessFlags = Diligent::CPU_ACCESS_WRITE;

        window.m_impl->device->CreateBuffer(vb_desc, nullptr, &vertex_buf);
        vb_capacity_bytes = new_cap;
    }

    void create_pipelines() {
        auto* dev = window.m_impl->device.RawPtr();
        const Diligent::TEXTURE_FORMAT color_fmt = window.m_impl->color_format();
        const Diligent::TEXTURE_FORMAT depth_fmt = window.m_impl->depth_format();
        const auto msaa_count = static_cast<Diligent::Uint8>(window.m_impl->sample_count);

        auto compile_src = [&](const char* name, Diligent::SHADER_TYPE type, const char* entry, const char* source) {
            Diligent::ShaderCreateInfo ci;
            ci.Desc.Name = name;
            ci.Desc.ShaderType = type;
            ci.Desc.UseCombinedTextureSamplers = true;
            ci.EntryPoint = entry;
            ci.Source = source;
            ci.SourceLanguage = Diligent::SHADER_SOURCE_LANGUAGE_HLSL;

            Diligent::RefCntAutoPtr<Diligent::IShader> shader;
            dev->CreateShader(ci, &shader);
            if (!shader) {
                throw std::runtime_error(std::string("Failed to compile shader: ") + name);
            }
            return shader;
        };

        auto vs = compile_src("Viz VS", Diligent::SHADER_TYPE_VERTEX, "VSMain", g_ShaderSource);
        auto ps_unlit = compile_src("Viz PS Unlit", Diligent::SHADER_TYPE_PIXEL, "PSMainUnlit", g_ShaderSource);
        auto ps_lit = compile_src("Viz PS Lit", Diligent::SHADER_TYPE_PIXEL, "PSMainLit", g_ShaderSource);

        auto tex_vs = compile_src("Viz Tex VS", Diligent::SHADER_TYPE_VERTEX, "TexVSMain", g_TexShaderSource);
        auto tex_ps = compile_src("Viz Tex PS", Diligent::SHADER_TYPE_PIXEL, "TexPSMain", g_TexShaderSource);

        Diligent::LayoutElement layout[] = {
            {0, 0, 3, Diligent::VT_FLOAT32, false},
            {1, 0, 3, Diligent::VT_FLOAT32, false},
            {2, 0, 4, Diligent::VT_FLOAT32, false},
        };

        Diligent::LayoutElement tex_layout[] = {
            {0, 0, 3, Diligent::VT_FLOAT32, false},
            {1, 0, 2, Diligent::VT_FLOAT32, false},
            {2, 0, 4, Diligent::VT_FLOAT32, false},
        };

        auto build_pso = [&](const char* name, Diligent::IShader* ps, Diligent::PRIMITIVE_TOPOLOGY topo, bool depth_test, bool depth_write, bool blend,
                             Diligent::RefCntAutoPtr<Diligent::IPipelineState>& out_pso, Diligent::RefCntAutoPtr<Diligent::IShaderResourceBinding>& out_srb) {
            Diligent::GraphicsPipelineStateCreateInfo pso_ci;
            pso_ci.PSODesc.Name = name;
            pso_ci.PSODesc.PipelineType = Diligent::PIPELINE_TYPE_GRAPHICS;
            pso_ci.pVS = vs;
            pso_ci.pPS = ps;

            auto& gp = pso_ci.GraphicsPipeline;
            gp.NumRenderTargets = 1;
            gp.RTVFormats[0] = color_fmt;
            gp.DSVFormat = depth_fmt;
            gp.PrimitiveTopology = topo;
            gp.SmplDesc.Count = msaa_count;

            gp.InputLayout.LayoutElements = layout;
            gp.InputLayout.NumElements = 3;

            gp.RasterizerDesc.CullMode = Diligent::CULL_MODE_NONE;
            gp.DepthStencilDesc.DepthEnable = depth_test;
            gp.DepthStencilDesc.DepthWriteEnable = depth_write;
            gp.DepthStencilDesc.DepthFunc = Diligent::COMPARISON_FUNC_LESS_EQUAL;

            auto& rt0 = gp.BlendDesc.RenderTargets[0];
            rt0.BlendEnable = blend;
            rt0.SrcBlend = Diligent::BLEND_FACTOR_SRC_ALPHA;
            rt0.DestBlend = Diligent::BLEND_FACTOR_INV_SRC_ALPHA;
            rt0.BlendOp = Diligent::BLEND_OPERATION_ADD;
            rt0.SrcBlendAlpha = Diligent::BLEND_FACTOR_ONE;
            rt0.DestBlendAlpha = Diligent::BLEND_FACTOR_INV_SRC_ALPHA;
            rt0.BlendOpAlpha = Diligent::BLEND_OPERATION_ADD;

            pso_ci.PSODesc.ResourceLayout.DefaultVariableType = Diligent::SHADER_RESOURCE_VARIABLE_TYPE_STATIC;

            dev->CreateGraphicsPipelineState(pso_ci, &out_pso);
            if (!out_pso) {
                throw std::runtime_error(std::string("Failed to create PSO: ") + name);
            }

            if (auto* var = out_pso->GetStaticVariableByName(Diligent::SHADER_TYPE_VERTEX, "CameraCB")) {
                var->Set(camera_cb);
            }
            out_pso->CreateShaderResourceBinding(&out_srb, true);
        };

        auto build_tex_pso = [&](const char* name, Diligent::FILTER_TYPE filter_t, Diligent::RefCntAutoPtr<Diligent::IPipelineState>& out_pso,
                                 Diligent::RefCntAutoPtr<Diligent::IShaderResourceBinding>& out_srb) {
            Diligent::GraphicsPipelineStateCreateInfo pso_ci;
            pso_ci.PSODesc.Name = name;
            pso_ci.PSODesc.PipelineType = Diligent::PIPELINE_TYPE_GRAPHICS;
            pso_ci.pVS = tex_vs;
            pso_ci.pPS = tex_ps;

            auto& gp = pso_ci.GraphicsPipeline;
            gp.NumRenderTargets = 1;
            gp.RTVFormats[0] = color_fmt;
            gp.DSVFormat = depth_fmt;
            gp.PrimitiveTopology = Diligent::PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
            gp.SmplDesc.Count = msaa_count;
            gp.InputLayout.LayoutElements = tex_layout;
            gp.InputLayout.NumElements = 3;
            gp.RasterizerDesc.CullMode = Diligent::CULL_MODE_NONE;
            gp.DepthStencilDesc.DepthEnable = false;
            gp.DepthStencilDesc.DepthWriteEnable = false;

            auto& rt0 = gp.BlendDesc.RenderTargets[0];
            rt0.BlendEnable = true;
            rt0.SrcBlend = Diligent::BLEND_FACTOR_SRC_ALPHA;
            rt0.DestBlend = Diligent::BLEND_FACTOR_INV_SRC_ALPHA;
            rt0.BlendOp = Diligent::BLEND_OPERATION_ADD;
            rt0.SrcBlendAlpha = Diligent::BLEND_FACTOR_ONE;
            rt0.DestBlendAlpha = Diligent::BLEND_FACTOR_INV_SRC_ALPHA;
            rt0.BlendOpAlpha = Diligent::BLEND_OPERATION_ADD;

            Diligent::ShaderResourceVariableDesc vars[] = {
                {Diligent::SHADER_TYPE_PIXEL, "g_Texture", Diligent::SHADER_RESOURCE_VARIABLE_TYPE_DYNAMIC},
            };
            Diligent::SamplerDesc sam;
            sam.MinFilter = filter_t;
            sam.MagFilter = filter_t;
            sam.MipFilter = filter_t;
            sam.AddressU = Diligent::TEXTURE_ADDRESS_CLAMP;
            sam.AddressV = Diligent::TEXTURE_ADDRESS_CLAMP;
            sam.AddressW = Diligent::TEXTURE_ADDRESS_CLAMP;

            Diligent::ImmutableSamplerDesc imtbl[] = {
                {Diligent::SHADER_TYPE_PIXEL, "g_Texture", sam},
            };
            pso_ci.PSODesc.ResourceLayout.DefaultVariableType = Diligent::SHADER_RESOURCE_VARIABLE_TYPE_STATIC;
            pso_ci.PSODesc.ResourceLayout.Variables = vars;
            pso_ci.PSODesc.ResourceLayout.NumVariables = 1;
            pso_ci.PSODesc.ResourceLayout.ImmutableSamplers = imtbl;
            pso_ci.PSODesc.ResourceLayout.NumImmutableSamplers = 1;

            dev->CreateGraphicsPipelineState(pso_ci, &out_pso);
            if (!out_pso) {
                throw std::runtime_error(std::string("Failed to create PSO: ") + name);
            }
            if (auto* var = out_pso->GetStaticVariableByName(Diligent::SHADER_TYPE_VERTEX, "CameraCB")) {
                var->Set(camera_cb);
            }
            out_pso->CreateShaderResourceBinding(&out_srb, true);
        };

        build_pso("Viz Lines 3D", ps_unlit, Diligent::PRIMITIVE_TOPOLOGY_LINE_LIST, true, true, false, pso_lines_3d, srb_lines_3d);
        build_pso("Viz Tris 3D", ps_unlit, Diligent::PRIMITIVE_TOPOLOGY_TRIANGLE_LIST, true, true, false, pso_tris_3d, srb_tris_3d);
        build_pso("Viz Lit 3D", ps_lit, Diligent::PRIMITIVE_TOPOLOGY_TRIANGLE_LIST, true, true, false, pso_lit_3d, srb_lit_3d);

        build_pso("Viz Lines 3D Alpha", ps_unlit, Diligent::PRIMITIVE_TOPOLOGY_LINE_LIST, true, false, true, pso_lines_3d_alpha, srb_lines_3d_alpha);
        build_pso("Viz Tris 3D Alpha", ps_unlit, Diligent::PRIMITIVE_TOPOLOGY_TRIANGLE_LIST, true, false, true, pso_tris_3d_alpha, srb_tris_3d_alpha);
        build_pso("Viz Lit 3D Alpha", ps_lit, Diligent::PRIMITIVE_TOPOLOGY_TRIANGLE_LIST, true, false, true, pso_lit_3d_alpha, srb_lit_3d_alpha);

        build_pso("Viz Lines 2D", ps_unlit, Diligent::PRIMITIVE_TOPOLOGY_LINE_LIST, false, false, true, pso_lines_2d, srb_lines_2d);
        build_pso("Viz Tris 2D", ps_unlit, Diligent::PRIMITIVE_TOPOLOGY_TRIANGLE_LIST, false, false, true, pso_tris_2d, srb_tris_2d);

        build_tex_pso("Viz Tex Linear 2D", Diligent::FILTER_TYPE_LINEAR, pso_tex_linear_2d, srb_tex_linear_2d);
        build_tex_pso("Viz Tex Nearest 2D", Diligent::FILTER_TYPE_POINT, pso_tex_nearest_2d, srb_tex_nearest_2d);
    }

    void set_cam_3d(const Camera3D& cam) {
        mode_3d = true;
        const float cp = std::cos(cam.pitch);
        cam_eye = {
            cam.target.x + cam.distance * cp * std::sin(cam.yaw),
            cam.target.y + cam.distance * std::sin(cam.pitch),
            cam.target.z + cam.distance * cp * std::cos(cam.yaw),
        };
        const Mat4 view = make_look_at(cam_eye, cam.target, {0.0f, 1.0f, 0.0f});
        const Mat4 proj = make_perspective(cam.fov_deg, window.aspect(), cam.near_z, cam.far_z, is_gl);
        view_proj = mul(proj, view);
    }

    void set_cam_2d(const Camera2D& cam) {
        mode_3d = false;
        const float half_h = cam.view_height * 0.5f;
        const float half_w = half_h * window.aspect();
        view_proj = make_ortho(cam.center.x - half_w, cam.center.x + half_w, cam.center.y - half_h, cam.center.y + half_h, -100.0f, 100.0f, is_gl);
    }

    float tri_dist2(Vec3 a, Vec3 b, Vec3 c) const {
        const float cx = (a.x + b.x + c.x) / 3.0f - cam_eye.x;
        const float cy = (a.y + b.y + c.y) / 3.0f - cam_eye.y;
        const float cz = (a.z + b.z + c.z) / 3.0f - cam_eye.z;
        return cx * cx + cy * cy + cz * cz;
    }

    void push_tri_colored(Vec3 a, Vec3 b, Vec3 c, Vec3 na, Vec3 nb, Vec3 nc, const Color& ca, const Color& cb, const Color& cc, bool lit) {
        const Vertex va{a.x, a.y, a.z, na.x, na.y, na.z, ca.r, ca.g, ca.b, ca.a};
        const Vertex vb{b.x, b.y, b.z, nb.x, nb.y, nb.z, cb.r, cb.g, cb.b, cb.a};
        const Vertex vc{c.x, c.y, c.z, nc.x, nc.y, nc.z, cc.r, cc.g, cc.b, cc.a};

        const bool is_alpha = mode_3d && (ca.a < 0.999f || cb.a < 0.999f || cc.a < 0.999f);
        if (is_alpha) {
            auto& dst = lit ? lit_alpha_list : tri_alpha_list;
            dst.push_back({{va, vb, vc}, tri_dist2(a, b, c)});
            return;
        }

        auto& dst = (lit && mode_3d) ? lit_verts : tri_verts;
        dst.push_back(va);
        dst.push_back(vb);
        dst.push_back(vc);
    }

    void push_tri(Vec3 a, Vec3 b, Vec3 c, Vec3 na, Vec3 nb, Vec3 nc, const Color& col, bool lit) {
        push_tri_colored(a, b, c, na, nb, nc, col, col, col, lit);
    }

    void push_flat_tri(Vec3 a, Vec3 b, Vec3 c, const Color& col, bool lit) {
        const Vec3 n = lit ? normalize(cross(sub(b, a), sub(c, a))) : Vec3{0.0f, 1.0f, 0.0f};
        push_tri(a, b, c, n, n, n, col, lit);
    }

    void push_label(Vec3 pos, std::string_view text, const Color& color) {
        if (!window.m_impl->frame_active || !ImGui::GetCurrentContext() || text.empty()) {
            return;
        }
        const float cx = view_proj.m[0] * pos.x + view_proj.m[4] * pos.y + view_proj.m[8] * pos.z + view_proj.m[12];
        const float cy = view_proj.m[1] * pos.x + view_proj.m[5] * pos.y + view_proj.m[9] * pos.z + view_proj.m[13];
        const float cz = view_proj.m[2] * pos.x + view_proj.m[6] * pos.y + view_proj.m[10] * pos.z + view_proj.m[14];
        const float cw = view_proj.m[3] * pos.x + view_proj.m[7] * pos.y + view_proj.m[11] * pos.z + view_proj.m[15];

        if (cw <= 1e-5f) {
            return;
        }

        const float ndc_x = cx / cw;
        const float ndc_y = cy / cw;
        const float ndc_z = cz / cw;

        if (is_gl ? (ndc_z < -1.0f || ndc_z > 1.0f) : (ndc_z < 0.0f || ndc_z > 1.0f)) {
            return;
        }
        if (ndc_x < -1.15f || ndc_x > 1.15f || ndc_y < -1.15f || ndc_y > 1.15f) {
            return;
        }

        const ImVec2 disp = ImGui::GetIO().DisplaySize;
        const float sx = (ndc_x * 0.5f + 0.5f) * disp.x;
        const float sy = (0.5f - ndc_y * 0.5f) * disp.y;

        const std::size_t off = label_chars.size();
        label_chars.insert(label_chars.end(), text.begin(), text.end());
        labels.push_back({sx, sy, off, text.size(), color});
    }

    void flush() {
        prune_retired_vbs();

        if (!window.m_impl->frame_active) {
            tex_quads.clear();
            lit_verts.clear();
            tri_verts.clear();
            line_verts.clear();
            lit_alpha_list.clear();
            tri_alpha_list.clear();
            line_alpha_list.clear();
            labels.clear();
            label_chars.clear();
            return;
        }

        if (!labels.empty() && ImGui::GetCurrentContext()) {
            ImDrawList* dl = ImGui::GetBackgroundDrawList();
            const ImU32 shadow_col = ImGui::ColorConvertFloat4ToU32(ImVec4(0.0f, 0.0f, 0.0f, 0.75f));
            const char* base = label_chars.data();
            for (const auto& lbl : labels) {
                const char* begin = base + lbl.offset;
                const char* end = begin + lbl.len;
                const ImU32 text_col = ImGui::ColorConvertFloat4ToU32(ImVec4(lbl.color.r, lbl.color.g, lbl.color.b, lbl.color.a));
                dl->AddText(ImVec2(lbl.x + 1.5f, lbl.y + 1.5f), shadow_col, begin, end);
                dl->AddText(ImVec2(lbl.x, lbl.y), text_col, begin, end);
            }
        }
        labels.clear();
        label_chars.clear();

        auto sort_alpha = [](auto& list) {
            if (list.size() > 1) {
                std::sort(list.begin(), list.end(), [](const auto& a, const auto& b) { return a.dist2 > b.dist2; });
            }
        };
        sort_alpha(lit_alpha_list);
        sort_alpha(tri_alpha_list);
        sort_alpha(line_alpha_list);

        const std::size_t tex_verts_count = tex_quads.size() * 6u;
        const std::size_t tex_bytes = tex_verts_count * sizeof(TexVertex);
        const std::size_t std_offset_bytes = (tex_bytes + 15u) & ~std::size_t{15u};

        const std::size_t lit_alpha_verts_count = lit_alpha_list.size() * 3u;
        const std::size_t tri_alpha_verts_count = tri_alpha_list.size() * 3u;
        const std::size_t line_alpha_verts_count = line_alpha_list.size() * 2u;
        const std::size_t std_verts_count = lit_verts.size() + tri_verts.size() + line_verts.size() + lit_alpha_verts_count + tri_alpha_verts_count + line_alpha_verts_count;

        const std::size_t total_bytes = (std_verts_count > 0) ? (std_offset_bytes + std_verts_count * sizeof(Vertex)) : tex_bytes;
        if (total_bytes == 0) {
            return;
        }

        auto* ctx = window.m_impl->context.RawPtr();

        {
            Diligent::MapHelper<Mat4> cb_data(ctx, camera_cb, Diligent::MAP_WRITE, Diligent::MAP_FLAG_DISCARD);
            *cb_data = view_proj;
        }

        ensure_vb_capacity_bytes(total_bytes);

        {
            Diligent::MapHelper<std::uint8_t> vb_bytes(ctx, vertex_buf, Diligent::MAP_WRITE, Diligent::MAP_FLAG_DISCARD);
            std::uint8_t* raw = vb_bytes;

            for (const TexQuadCmd& q : tex_quads) {
                std::memcpy(raw, q.v, sizeof(q.v));
                raw += sizeof(q.v);
            }

            if (std_verts_count > 0) {
                std::uint8_t* dst = static_cast<std::uint8_t*>(vb_bytes) + std_offset_bytes;
                auto copy_vec = [&](const std::vector<Vertex>& v) {
                    if (!v.empty()) {
                        const std::size_t nbytes = v.size() * sizeof(Vertex);
                        std::memcpy(dst, v.data(), nbytes);
                        dst += nbytes;
                    }
                };
                auto copy_alpha_tris = [&](const std::vector<AlphaTri>& tris) {
                    for (const AlphaTri& t : tris) {
                        std::memcpy(dst, t.v, sizeof(t.v));
                        dst += sizeof(t.v);
                    }
                };
                auto copy_alpha_lines = [&](const std::vector<AlphaLine>& lines) {
                    for (const AlphaLine& l : lines) {
                        std::memcpy(dst, l.v, sizeof(l.v));
                        dst += sizeof(l.v);
                    }
                };

                copy_vec(lit_verts);
                copy_vec(tri_verts);
                copy_vec(line_verts);
                copy_alpha_tris(lit_alpha_list);
                copy_alpha_tris(tri_alpha_list);
                copy_alpha_lines(line_alpha_list);
            }
        }

        if (!tex_quads.empty()) {
            Diligent::IBuffer* p_vbs[] = {vertex_buf};
            Diligent::Uint64 zero_off[] = {0};
            ctx->SetVertexBuffers(0, 1, p_vbs, zero_off, Diligent::RESOURCE_STATE_TRANSITION_MODE_TRANSITION, Diligent::SET_VERTEX_BUFFERS_FLAG_RESET);

            std::size_t qi = 0;
            Diligent::Uint32 tv_off = 0;
            while (qi < tex_quads.size()) {
                std::size_t qend = qi + 1;
                while (qend < tex_quads.size() && tex_quads[qend].srv == tex_quads[qi].srv && tex_quads[qend].filter == tex_quads[qi].filter) {
                    ++qend;
                }
                const auto v_count = static_cast<Diligent::Uint32>((qend - qi) * 6u);
                auto* pso = (tex_quads[qi].filter == TextureFilter::Linear) ? pso_tex_linear_2d.RawPtr() : pso_tex_nearest_2d.RawPtr();
                auto* srb = (tex_quads[qi].filter == TextureFilter::Linear) ? srb_tex_linear_2d.RawPtr() : srb_tex_nearest_2d.RawPtr();
                if (auto* var = srb->GetVariableByName(Diligent::SHADER_TYPE_PIXEL, "g_Texture")) {
                    var->Set(tex_quads[qi].srv);
                }
                ctx->SetPipelineState(pso);
                ctx->CommitShaderResources(srb, Diligent::RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
                ctx->Draw({v_count, Diligent::DRAW_FLAG_VERIFY_ALL, 1, tv_off});
                tv_off += v_count;
                qi = qend;
            }
        }

        if (std_verts_count > 0) {
            Diligent::IBuffer* p_vbs[] = {vertex_buf};
            Diligent::Uint64 std_off[] = {static_cast<Diligent::Uint64>(std_offset_bytes)};
            ctx->SetVertexBuffers(0, 1, p_vbs, std_off, Diligent::RESOURCE_STATE_TRANSITION_MODE_TRANSITION, Diligent::SET_VERTEX_BUFFERS_FLAG_RESET);

            Diligent::Uint32 vert_offset = 0;
            auto draw_batch = [&](std::size_t count_sz, Diligent::IPipelineState* pso, Diligent::IShaderResourceBinding* srb) {
                if (count_sz == 0) {
                    return;
                }
                const auto count = static_cast<Diligent::Uint32>(count_sz);
                ctx->SetPipelineState(pso);
                ctx->CommitShaderResources(srb, Diligent::RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
                ctx->Draw({count, Diligent::DRAW_FLAG_VERIFY_ALL, 1, vert_offset});
                vert_offset += count;
            };

            if (mode_3d) {
                draw_batch(lit_verts.size(), pso_lit_3d, srb_lit_3d);
                draw_batch(tri_verts.size(), pso_tris_3d, srb_tris_3d);
                draw_batch(line_verts.size(), pso_lines_3d, srb_lines_3d);
                draw_batch(lit_alpha_verts_count, pso_lit_3d_alpha, srb_lit_3d_alpha);
                draw_batch(tri_alpha_verts_count, pso_tris_3d_alpha, srb_tris_3d_alpha);
                draw_batch(line_alpha_verts_count, pso_lines_3d_alpha, srb_lines_3d_alpha);
            } else {
                draw_batch(lit_verts.size(), pso_tris_2d, srb_tris_2d);
                draw_batch(tri_verts.size(), pso_tris_2d, srb_tris_2d);
                draw_batch(line_verts.size(), pso_lines_2d, srb_lines_2d);
                draw_batch(lit_alpha_verts_count, pso_tris_2d, srb_tris_2d);
                draw_batch(tri_alpha_verts_count, pso_tris_2d, srb_tris_2d);
                draw_batch(line_alpha_verts_count, pso_lines_2d, srb_lines_2d);
            }
        }

        const std::uint64_t cur_frame = window.m_impl->frame_index;
        for (TexQuadCmd& q : tex_quads) {
            if (q.tex) {
                retired_textures.push_back({std::move(q.tex), cur_frame});
            }
        }
        tex_quads.clear();
        lit_verts.clear();
        tri_verts.clear();
        line_verts.clear();
        lit_alpha_list.clear();
        tri_alpha_list.clear();
        line_alpha_list.clear();
    }
};

Renderer::Renderer(Window& window) : m_impl(std::make_unique<Impl>(window)) {}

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

void Renderer::line_2d(Vec2 a, Vec2 b, const Color& color, float thickness) {
    if (thickness <= 0.0f) {
        line_3d({a.x, a.y, 0.0f}, {b.x, b.y, 0.0f}, color);
        return;
    }

    const float dx = b.x - a.x;
    const float dy = b.y - a.y;
    const float len = std::sqrt(dx * dx + dy * dy);
    if (len <= 1e-6f) {
        return;
    }

    const float half_w = thickness * 0.5f;
    const float nx = (-dy / len) * half_w;
    const float ny = (dx / len) * half_w;

    const Vec3 p0{a.x + nx, a.y + ny, 0.0f};
    const Vec3 p1{a.x - nx, a.y - ny, 0.0f};
    const Vec3 p2{b.x - nx, b.y - ny, 0.0f};
    const Vec3 p3{b.x + nx, b.y + ny, 0.0f};
    m_impl->push_flat_tri(p0, p1, p2, color, false);
    m_impl->push_flat_tri(p0, p2, p3, color, false);
}

void Renderer::polyline_2d(const std::vector<Vec2>& pts, const Color& color, float thickness, bool closed) {
    if (pts.size() < 2) {
        return;
    }

    if (thickness <= 0.0f) {
        for (std::size_t i = 0; i + 1 < pts.size(); ++i) {
            line_2d(pts[i], pts[i + 1], color, 0.0f);
        }
        if (closed) {
            line_2d(pts.back(), pts.front(), color, 0.0f);
        }
        return;
    }

    auto& clean = m_impl->scratch_poly_clean;
    clean.clear();
    for (const Vec2& p : pts) {
        if (clean.empty()) {
            clean.push_back(p);
        } else {
            const float dx = p.x - clean.back().x;
            const float dy = p.y - clean.back().y;
            if (dx * dx + dy * dy > 1e-12f) {
                clean.push_back(p);
            }
        }
    }
    if (closed) {
        while (clean.size() > 1) {
            const float dx = clean.back().x - clean.front().x;
            const float dy = clean.back().y - clean.front().y;
            if (dx * dx + dy * dy <= 1e-12f) {
                clean.pop_back();
            } else {
                break;
            }
        }
    }

    const std::size_t m = clean.size();
    if (m < 2) {
        return;
    }

    const std::size_t seg_count = closed ? m : (m - 1);
    auto& seg_dir = m_impl->scratch_poly_dir;
    auto& seg_norm = m_impl->scratch_poly_norm;
    auto& seg_len = m_impl->scratch_poly_len;
    seg_dir.resize(seg_count);
    seg_norm.resize(seg_count);
    seg_len.resize(seg_count);

    for (std::size_t s = 0; s < seg_count; ++s) {
        const Vec2& a = clean[s];
        const Vec2& b = clean[(s + 1) % m];
        const float dx = b.x - a.x;
        const float dy = b.y - a.y;
        const float len = std::sqrt(dx * dx + dy * dy);
        seg_len[s] = len;
        seg_dir[s] = {dx / len, dy / len};
        seg_norm[s] = {-seg_dir[s].y, seg_dir[s].x};
    }

    const float half_w = thickness * 0.5f;
    constexpr float kMiterLimit = 2.5f;
    constexpr float kMinDenom = 2.0f / (kMiterLimit * kMiterLimit);

    auto& left_in = m_impl->scratch_poly_lin;
    auto& right_in = m_impl->scratch_poly_rin;
    auto& left_out = m_impl->scratch_poly_lout;
    auto& right_out = m_impl->scratch_poly_rout;
    left_in.resize(m);
    right_in.resize(m);
    left_out.resize(m);
    right_out.resize(m);

    for (std::size_t v = 0; v < m; ++v) {
        const Vec2& p = clean[v];
        if (!closed && v == 0) {
            left_out[v] = {p.x + seg_norm[0].x * half_w, p.y + seg_norm[0].y * half_w};
            right_out[v] = {p.x - seg_norm[0].x * half_w, p.y - seg_norm[0].y * half_w};
            continue;
        }
        if (!closed && v == m - 1) {
            left_in[v] = {p.x + seg_norm[m - 2].x * half_w, p.y + seg_norm[m - 2].y * half_w};
            right_in[v] = {p.x - seg_norm[m - 2].x * half_w, p.y - seg_norm[m - 2].y * half_w};
            continue;
        }

        const std::size_t prev_s = (v + m - 1) % m;
        const std::size_t next_s = v;
        const Vec2& d0 = seg_dir[prev_s];
        const Vec2& d1 = seg_dir[next_s];
        const Vec2& n0 = seg_norm[prev_s];
        const Vec2& n1 = seg_norm[next_s];

        const float dot_d = d0.x * d1.x + d0.y * d1.y;
        const float denom = 1.0f + dot_d;
        const float cross_d = d0.x * d1.y - d0.y * d1.x;
        const float miter_along = denom > 1e-6f ? (half_w * std::abs(cross_d) / denom) : 1e30f;
        const float min_seg = std::min(seg_len[prev_s], seg_len[next_s]);

        if (denom >= kMinDenom && miter_along <= 0.95f * min_seg) {
            const float inv_denom = half_w / denom;
            const float mx = (n0.x + n1.x) * inv_denom;
            const float my = (n0.y + n1.y) * inv_denom;
            const Vec2 vl{p.x + mx, p.y + my};
            const Vec2 vr{p.x - mx, p.y - my};
            left_in[v] = vl;
            left_out[v] = vl;
            right_in[v] = vr;
            right_out[v] = vr;
        } else {
            left_in[v] = {p.x + n0.x * half_w, p.y + n0.y * half_w};
            right_in[v] = {p.x - n0.x * half_w, p.y - n0.y * half_w};
            left_out[v] = {p.x + n1.x * half_w, p.y + n1.y * half_w};
            right_out[v] = {p.x - n1.x * half_w, p.y - n1.y * half_w};

            if (cross_d > 1e-6f) {
                m_impl->push_flat_tri({p.x, p.y, 0.0f}, {right_in[v].x, right_in[v].y, 0.0f}, {right_out[v].x, right_out[v].y, 0.0f}, color, false);
            } else if (cross_d < -1e-6f) {
                m_impl->push_flat_tri({p.x, p.y, 0.0f}, {left_out[v].x, left_out[v].y, 0.0f}, {left_in[v].x, left_in[v].y, 0.0f}, color, false);
            }
        }
    }

    for (std::size_t s = 0; s < seg_count; ++s) {
        const std::size_t nv = (s + 1) % m;
        const Vec3 p0{left_out[s].x, left_out[s].y, 0.0f};
        const Vec3 p1{right_out[s].x, right_out[s].y, 0.0f};
        const Vec3 p2{right_in[nv].x, right_in[nv].y, 0.0f};
        const Vec3 p3{left_in[nv].x, left_in[nv].y, 0.0f};
        m_impl->push_flat_tri(p0, p1, p2, color, false);
        m_impl->push_flat_tri(p0, p2, p3, color, false);
    }
}

void Renderer::point_2d(Vec2 p, const Color& color, float radius) {
    circle_2d(p, radius, color, true, 12);
}

void Renderer::points_2d(const std::vector<Vec2>& pts, const Color& color, float radius) {
    for (const Vec2& p : pts) {
        point_2d(p, color, radius);
    }
}

void Renderer::arrow_2d(Vec2 a, Vec2 b, const Color& color, float thickness, float head_size) {
    line_2d(a, b, color, thickness);

    const float dx = b.x - a.x;
    const float dy = b.y - a.y;
    const float len = std::sqrt(dx * dx + dy * dy);
    if (len <= 1e-6f) {
        return;
    }

    const float ux = dx / len;
    const float uy = dy / len;
    const float px = -uy;
    const float py = ux;
    const float h = std::min(head_size, len * 0.45f);
    const float w = h * 0.55f;

    const Vec2 tip{b.x, b.y};
    const Vec2 left{b.x - ux * h + px * w, b.y - uy * h + py * w};
    const Vec2 right{b.x - ux * h - px * w, b.y - uy * h - py * w};
    m_impl->push_flat_tri({tip.x, tip.y, 0.0f}, {left.x, left.y, 0.0f}, {right.x, right.y, 0.0f}, color, false);
}

void Renderer::rect_2d(Vec2 min_pt, Vec2 max_pt, const Color& color, bool filled) {
    if (filled) {
        const Vec3 bl{min_pt.x, min_pt.y, 0.0f};
        const Vec3 br{max_pt.x, min_pt.y, 0.0f};
        const Vec3 tr{max_pt.x, max_pt.y, 0.0f};
        const Vec3 tl{min_pt.x, max_pt.y, 0.0f};
        m_impl->push_flat_tri(bl, br, tr, color, false);
        m_impl->push_flat_tri(bl, tr, tl, color, false);
    } else {
        line_2d({min_pt.x, min_pt.y}, {max_pt.x, min_pt.y}, color);
        line_2d({max_pt.x, min_pt.y}, {max_pt.x, max_pt.y}, color);
        line_2d({max_pt.x, max_pt.y}, {min_pt.x, max_pt.y}, color);
        line_2d({min_pt.x, max_pt.y}, {min_pt.x, min_pt.y}, color);
    }
}

void Renderer::box_2d(Vec2 center, Vec2 size, float angle_rad, const Color& color, bool filled) {
    const float hx = size.x * 0.5f;
    const float hy = size.y * 0.5f;
    const float c = std::cos(angle_rad);
    const float s = std::sin(angle_rad);

    auto xf = [&](float lx, float ly) -> Vec2 {
        return {center.x + lx * c - ly * s, center.y + lx * s + ly * c};
    };

    const Vec2 p0 = xf(-hx, -hy);
    const Vec2 p1 = xf(hx, -hy);
    const Vec2 p2 = xf(hx, hy);
    const Vec2 p3 = xf(-hx, hy);

    if (filled) {
        m_impl->push_flat_tri({p0.x, p0.y, 0.0f}, {p1.x, p1.y, 0.0f}, {p2.x, p2.y, 0.0f}, color, false);
        m_impl->push_flat_tri({p0.x, p0.y, 0.0f}, {p2.x, p2.y, 0.0f}, {p3.x, p3.y, 0.0f}, color, false);
    } else {
        line_2d(p0, p1, color);
        line_2d(p1, p2, color);
        line_2d(p2, p3, color);
        line_2d(p3, p0, color);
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
            m_impl->push_flat_tri({center.x, center.y, 0.0f}, {p0.x, p0.y, 0.0f}, {p1.x, p1.y, 0.0f}, color, false);
        } else {
            line_2d(p0, p1, color);
        }
    }
}

void Renderer::plot_2d(const std::vector<float>& ys, float x_min, float x_max, const Color& color, float thickness) {
    if (ys.size() < 2) {
        return;
    }
    const float span = x_max - x_min;
    if (thickness > 0.0f) {
        auto& pts = m_impl->scratch_pts_2d;
        pts.clear();
        pts.reserve(ys.size());
        for (std::size_t i = 0; i < ys.size(); ++i) {
            const float t = static_cast<float>(i) / static_cast<float>(ys.size() - 1);
            pts.push_back({x_min + t * span, ys[i]});
        }
        polyline_2d(pts, color, thickness, false);
        return;
    }
    for (std::size_t i = 0; i + 1 < ys.size(); ++i) {
        const float t0 = static_cast<float>(i) / static_cast<float>(ys.size() - 1);
        const float t1 = static_cast<float>(i + 1) / static_cast<float>(ys.size() - 1);
        line_2d({x_min + t0 * span, ys[i]}, {x_min + t1 * span, ys[i + 1]}, color, 0.0f);
    }
}

void Renderer::quadratic_bezier_2d(Vec2 p0, Vec2 p1, Vec2 p2, const Color& color, float thickness, int segments) {
    const int segs = std::max(segments, 4);
    auto& pts = m_impl->scratch_pts_2d;
    pts.clear();
    pts.reserve(static_cast<std::size_t>(segs + 1));
    for (int i = 0; i <= segs; ++i) {
        const float t = static_cast<float>(i) / static_cast<float>(segs);
        const float u = 1.0f - t;
        pts.push_back({
            u * u * p0.x + 2.0f * u * t * p1.x + t * t * p2.x,
            u * u * p0.y + 2.0f * u * t * p1.y + t * t * p2.y,
        });
    }
    polyline_2d(pts, color, thickness, false);
}

void Renderer::cubic_bezier_2d(Vec2 p0, Vec2 p1, Vec2 p2, Vec2 p3, const Color& color, float thickness, int segments) {
    const int segs = std::max(segments, 4);
    auto& pts = m_impl->scratch_pts_2d;
    pts.clear();
    pts.reserve(static_cast<std::size_t>(segs + 1));
    for (int i = 0; i <= segs; ++i) {
        const float t = static_cast<float>(i) / static_cast<float>(segs);
        const float u = 1.0f - t;
        pts.push_back({
            u * u * u * p0.x + 3.0f * u * u * t * p1.x + 3.0f * u * t * t * p2.x + t * t * t * p3.x,
            u * u * u * p0.y + 3.0f * u * u * t * p1.y + 3.0f * u * t * t * p2.y + t * t * t * p3.y,
        });
    }
    polyline_2d(pts, color, thickness, false);
}

void Renderer::catmull_rom_2d(const std::vector<Vec2>& control_points, const Color& color, float thickness, int segments_per_span, bool closed) {
    const std::size_t n = control_points.size();
    if (n < 2) {
        return;
    }
    const int segs = std::max(segments_per_span, 2);

    auto at = [&](int i) -> Vec2 {
        if (closed) {
            const int m = static_cast<int>(n);
            return control_points[static_cast<std::size_t>((i % m + m) % m)];
        }
        return control_points[static_cast<std::size_t>(std::clamp(i, 0, static_cast<int>(n) - 1))];
    };

    auto& pts = m_impl->scratch_pts_2d;
    pts.clear();
    const int spans = closed ? static_cast<int>(n) : static_cast<int>(n) - 1;
    pts.reserve(static_cast<std::size_t>(spans * segs + (closed ? 0 : 1)));

    for (int s = 0; s < spans; ++s) {
        const Vec2 p0 = at(s - 1);
        const Vec2 p1 = at(s);
        const Vec2 p2 = at(s + 1);
        const Vec2 p3 = at(s + 2);
        const int i_start = (s == 0) ? 0 : 1;
        const int i_end = (closed && s == spans - 1) ? (segs - 1) : segs;
        for (int i = i_start; i <= i_end; ++i) {
            const float t = static_cast<float>(i) / static_cast<float>(segs);
            pts.push_back(catmull_rom_eval(p0, p1, p2, p3, t));
        }
    }
    polyline_2d(pts, color, thickness, closed);
}

void Renderer::image_2d(const Texture& tex, Vec2 min_pt, Vec2 max_pt, const Color& tint) {
    if (!tex.valid()) {
        return;
    }
    Impl::TexQuadCmd cmd;
    cmd.tex = tex.m_impl->tex;
    cmd.srv = tex.m_impl->srv;
    cmd.filter = tex.m_impl->filter;
    const TexVertex bl{min_pt.x, min_pt.y, 0.0f, 0.0f, 1.0f, tint.r, tint.g, tint.b, tint.a};
    const TexVertex br{max_pt.x, min_pt.y, 0.0f, 1.0f, 1.0f, tint.r, tint.g, tint.b, tint.a};
    const TexVertex tr{max_pt.x, max_pt.y, 0.0f, 1.0f, 0.0f, tint.r, tint.g, tint.b, tint.a};
    const TexVertex tl{min_pt.x, max_pt.y, 0.0f, 0.0f, 0.0f, tint.r, tint.g, tint.b, tint.a};
    cmd.v[0] = bl;
    cmd.v[1] = br;
    cmd.v[2] = tr;
    cmd.v[3] = bl;
    cmd.v[4] = tr;
    cmd.v[5] = tl;
    m_impl->tex_quads.push_back(cmd);
}

void Renderer::image_2d(const Texture& tex, Vec2 center, Vec2 size, float angle_rad, const Color& tint) {
    if (!tex.valid()) {
        return;
    }
    const float hx = size.x * 0.5f;
    const float hy = size.y * 0.5f;
    const float c = std::cos(angle_rad);
    const float s = std::sin(angle_rad);
    auto xf = [&](float lx, float ly) -> Vec2 {
        return {center.x + lx * c - ly * s, center.y + lx * s + ly * c};
    };
    const Vec2 p0 = xf(-hx, -hy);
    const Vec2 p1 = xf(hx, -hy);
    const Vec2 p2 = xf(hx, hy);
    const Vec2 p3 = xf(-hx, hy);

    Impl::TexQuadCmd cmd;
    cmd.tex = tex.m_impl->tex;
    cmd.srv = tex.m_impl->srv;
    cmd.filter = tex.m_impl->filter;
    const TexVertex bl{p0.x, p0.y, 0.0f, 0.0f, 1.0f, tint.r, tint.g, tint.b, tint.a};
    const TexVertex br{p1.x, p1.y, 0.0f, 1.0f, 1.0f, tint.r, tint.g, tint.b, tint.a};
    const TexVertex tr{p2.x, p2.y, 0.0f, 1.0f, 0.0f, tint.r, tint.g, tint.b, tint.a};
    const TexVertex tl{p3.x, p3.y, 0.0f, 0.0f, 0.0f, tint.r, tint.g, tint.b, tint.a};
    cmd.v[0] = bl;
    cmd.v[1] = br;
    cmd.v[2] = tr;
    cmd.v[3] = bl;
    cmd.v[4] = tr;
    cmd.v[5] = tl;
    m_impl->tex_quads.push_back(cmd);
}

void Renderer::imshow_2d(const std::uint8_t* rgba_pixels, int width, int height, Vec2 min_pt, Vec2 max_pt, TextureFilter filter) {
    if (!rgba_pixels || width <= 0 || height <= 0) {
        return;
    }
    if (m_impl->window.m_impl->frame_index != m_impl->tex_pool_frame) {
        m_impl->tex_pool_frame = m_impl->window.m_impl->frame_index;
        m_impl->tex_pool_cursor = 0;
    }
    const std::size_t slot = m_impl->tex_pool_cursor++;
    if (slot >= m_impl->tex_pool.size()) {
        m_impl->tex_pool.push_back(std::make_unique<Texture>(m_impl->window, width, height, rgba_pixels, filter));
    } else {
        auto& t = m_impl->tex_pool[slot];
        if (!t || t->width() != width || t->height() != height || t->filter() != filter) {
            t = std::make_unique<Texture>(m_impl->window, width, height, rgba_pixels, filter);
        } else {
            t->update(rgba_pixels);
        }
    }
    image_2d(*m_impl->tex_pool[slot], min_pt, max_pt);
}

void Renderer::imshow_2d(const std::vector<float>& values, int cols, int rows, Vec2 min_pt, Vec2 max_pt, Colormap cmap, float v_min, float v_max, TextureFilter filter) {
    if (cols < 1 || rows < 1) {
        return;
    }
    const std::size_t expected = static_cast<std::size_t>(cols) * static_cast<std::size_t>(rows);
    if (values.size() < expected) {
        return;
    }

    float lo = v_min;
    float hi = v_max;
    if (lo >= hi) {
        lo = values[0];
        hi = values[0];
        for (std::size_t i = 1; i < expected; ++i) {
            lo = std::min(lo, values[i]);
            hi = std::max(hi, values[i]);
        }
    }
    const float span = hi - lo;

    m_impl->imshow_rgba_scratch.resize(expected * 4u);
    auto to_u8 = [](float x) -> std::uint8_t {
        return static_cast<std::uint8_t>(std::round(std::clamp(x, 0.0f, 1.0f) * 255.0f));
    };

    for (int r = 0; r < rows; ++r) {
        const int src_r = rows - 1 - r;
        for (int c = 0; c < cols; ++c) {
            const float val = values[static_cast<std::size_t>(src_r) * static_cast<std::size_t>(cols) + static_cast<std::size_t>(c)];
            const float t = span > 1e-6f ? (val - lo) / span : 0.5f;
            const Color col = colormap_sample(cmap, t);
            const std::size_t di = (static_cast<std::size_t>(r) * static_cast<std::size_t>(cols) + static_cast<std::size_t>(c)) * 4u;
            m_impl->imshow_rgba_scratch[di + 0] = to_u8(col.r);
            m_impl->imshow_rgba_scratch[di + 1] = to_u8(col.g);
            m_impl->imshow_rgba_scratch[di + 2] = to_u8(col.b);
            m_impl->imshow_rgba_scratch[di + 3] = 255u;
        }
    }

    imshow_2d(m_impl->imshow_rgba_scratch.data(), cols, rows, min_pt, max_pt, filter);
}

void Renderer::heatmap_2d(const std::vector<float>& values, int cols, int rows, Vec2 min_pt, Vec2 max_pt, float v_min, float v_max, Colormap cmap) {
    if (cols < 1 || rows < 1) {
        return;
    }
    const std::size_t expected = static_cast<std::size_t>(cols) * static_cast<std::size_t>(rows);
    if (values.size() < expected) {
        return;
    }

    float lo = v_min;
    float hi = v_max;
    if (lo >= hi) {
        lo = values[0];
        hi = values[0];
        for (std::size_t i = 1; i < expected; ++i) {
            lo = std::min(lo, values[i]);
            hi = std::max(hi, values[i]);
        }
    }
    const float span = hi - lo;

    const float cw = (max_pt.x - min_pt.x) / static_cast<float>(cols);
    const float ch = (max_pt.y - min_pt.y) / static_cast<float>(rows);

    for (int r = 0; r < rows; ++r) {
        const float y0 = min_pt.y + static_cast<float>(r) * ch;
        const float y1 = y0 + ch;
        for (int c = 0; c < cols; ++c) {
            const float x0 = min_pt.x + static_cast<float>(c) * cw;
            const float x1 = x0 + cw;
            const float val = values[static_cast<std::size_t>(r) * static_cast<std::size_t>(cols) + static_cast<std::size_t>(c)];
            const float t = span > 1e-6f ? (val - lo) / span : 0.5f;
            rect_2d({x0, y0}, {x1, y1}, colormap_sample(cmap, t), true);
        }
    }
}

void Renderer::cells_2d(const std::vector<Color>& cells, int cols, int rows, Vec2 min_pt, Vec2 max_pt) {
    if (cols < 1 || rows < 1) {
        return;
    }
    const std::size_t expected = static_cast<std::size_t>(cols) * static_cast<std::size_t>(rows);
    if (cells.size() < expected) {
        return;
    }

    const float cw = (max_pt.x - min_pt.x) / static_cast<float>(cols);
    const float ch = (max_pt.y - min_pt.y) / static_cast<float>(rows);

    for (int r = 0; r < rows; ++r) {
        const float y0 = min_pt.y + static_cast<float>(r) * ch;
        const float y1 = y0 + ch;
        for (int c = 0; c < cols; ++c) {
            const float x0 = min_pt.x + static_cast<float>(c) * cw;
            const float x1 = x0 + cw;
            const Color& col = cells[static_cast<std::size_t>(r) * static_cast<std::size_t>(cols) + static_cast<std::size_t>(c)];
            rect_2d({x0, y0}, {x1, y1}, col, true);
        }
    }
}

void Renderer::plot_axes_2d(Vec2 min_pt, Vec2 max_pt, const PlotAxesDesc& desc) {
    const float w = max_pt.x - min_pt.x;
    const float h = max_pt.y - min_pt.y;
    if (w <= 1e-6f || h <= 1e-6f) {
        return;
    }

    rect_2d(min_pt, max_pt, desc.axis_color, false);

    const float tick_len_x = h * 0.022f;
    const float tick_len_y = w * 0.018f;
    char buf[32];

    if (desc.x_ticks >= 2) {
        const float step = nice_num(w / static_cast<float>(desc.x_ticks - 1), true);
        const float first = std::ceil((min_pt.x - step * 1e-4f) / step) * step;
        int guard = 0;
        for (float x = first; x <= max_pt.x + step * 1e-4f && guard < 64; x += step, ++guard) {
            if (desc.show_grid && x > min_pt.x + step * 1e-3f && x < max_pt.x - step * 1e-3f) {
                line_2d({x, min_pt.y}, {x, max_pt.y}, desc.grid_color);
            }
            line_2d({x, min_pt.y}, {x, min_pt.y - tick_len_x}, desc.axis_color);
            format_tick(buf, sizeof(buf), x);
            label_2d({x - w * 0.018f, min_pt.y - tick_len_x * 1.4f}, buf, desc.text_color);
        }
    }

    if (desc.y_ticks >= 2) {
        const float step = nice_num(h / static_cast<float>(desc.y_ticks - 1), true);
        const float first = std::ceil((min_pt.y - step * 1e-4f) / step) * step;
        int guard = 0;
        for (float y = first; y <= max_pt.y + step * 1e-4f && guard < 64; y += step, ++guard) {
            if (desc.show_grid && y > min_pt.y + step * 1e-3f && y < max_pt.y - step * 1e-3f) {
                line_2d({min_pt.x, y}, {max_pt.x, y}, desc.grid_color);
            }
            line_2d({min_pt.x, y}, {min_pt.x - tick_len_y, y}, desc.axis_color);
            format_tick(buf, sizeof(buf), y);
            label_2d({min_pt.x - tick_len_y * 4.5f, y + h * 0.015f}, buf, desc.text_color);
        }
    }

    if (!desc.title.empty()) {
        label_2d({min_pt.x + w * 0.38f, max_pt.y + h * 0.08f}, desc.title, desc.text_color);
    }
    if (!desc.x_label.empty()) {
        label_2d({min_pt.x + w * 0.45f, min_pt.y - h * 0.14f}, desc.x_label, desc.text_color);
    }
    if (!desc.y_label.empty()) {
        label_2d({min_pt.x - w * 0.14f, max_pt.y + h * 0.05f}, desc.y_label, desc.text_color);
    }
}

void Renderer::colorbar_2d(Vec2 min_pt, Vec2 max_pt, Colormap cmap, float v_min, float v_max, std::string_view label, int ticks) {
    const float w = max_pt.x - min_pt.x;
    const float h = max_pt.y - min_pt.y;
    if (w <= 1e-6f || h <= 1e-6f) {
        return;
    }

    const bool vertical = (h >= w);
    constexpr int kSteps = 64;
    auto& ramp = m_impl->scratch_ramp;
    ramp.resize(static_cast<std::size_t>(kSteps));
    for (int i = 0; i < kSteps; ++i) {
        ramp[static_cast<std::size_t>(i)] = static_cast<float>(i) / static_cast<float>(kSteps - 1);
    }

    if (vertical) {
        imshow_2d(ramp, 1, kSteps, min_pt, max_pt, cmap, 0.0f, 1.0f, TextureFilter::Linear);
    } else {
        imshow_2d(ramp, kSteps, 1, min_pt, max_pt, cmap, 0.0f, 1.0f, TextureFilter::Linear);
    }
    rect_2d(min_pt, max_pt, Color::gray(0.75f), false);

    char buf[32];
    const int n_ticks = std::max(ticks, 2);
    for (int i = 0; i < n_ticks; ++i) {
        const float frac = static_cast<float>(i) / static_cast<float>(n_ticks - 1);
        const float val = v_min + frac * (v_max - v_min);
        format_tick(buf, sizeof(buf), val);
        if (vertical) {
            const float y = min_pt.y + frac * h;
            line_2d({max_pt.x, y}, {max_pt.x + w * 0.25f, y}, Color::gray(0.75f));
            label_2d({max_pt.x + w * 0.35f, y + h * 0.015f}, buf, Color::white());
        } else {
            const float x = min_pt.x + frac * w;
            line_2d({x, min_pt.y}, {x, min_pt.y - h * 0.25f}, Color::gray(0.75f));
            label_2d({x - w * 0.02f, min_pt.y - h * 0.55f}, buf, Color::white());
        }
    }

    if (!label.empty()) {
        label_2d({min_pt.x, max_pt.y + (vertical ? h * 0.06f : h * 0.45f)}, label, Color::white());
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

void Renderer::axes_2d(float length) {
    arrow_2d({0.0f, 0.0f}, {length, 0.0f}, Color::red(), 0.0f, length * 0.06f);
    arrow_2d({0.0f, 0.0f}, {0.0f, length}, Color::green(), 0.0f, length * 0.06f);
}

void Renderer::label_2d(Vec2 pos, std::string_view text, const Color& color) {
    m_impl->push_label({pos.x, pos.y, 0.0f}, text, color);
}

void Renderer::line_3d(Vec3 a, Vec3 b, const Color& color) {
    const Vertex va{a.x, a.y, a.z, 0.0f, 1.0f, 0.0f, color.r, color.g, color.b, color.a};
    const Vertex vb{b.x, b.y, b.z, 0.0f, 1.0f, 0.0f, color.r, color.g, color.b, color.a};
    if (m_impl->mode_3d && color.a < 0.999f) {
        const float cx = (a.x + b.x) * 0.5f - m_impl->cam_eye.x;
        const float cy = (a.y + b.y) * 0.5f - m_impl->cam_eye.y;
        const float cz = (a.z + b.z) * 0.5f - m_impl->cam_eye.z;
        m_impl->line_alpha_list.push_back({{va, vb}, cx * cx + cy * cy + cz * cz});
    } else {
        m_impl->line_verts.push_back(va);
        m_impl->line_verts.push_back(vb);
    }
}

void Renderer::polyline_3d(const std::vector<Vec3>& pts, const Color& color, bool closed) {
    if (pts.size() < 2) {
        return;
    }
    for (std::size_t i = 0; i + 1 < pts.size(); ++i) {
        line_3d(pts[i], pts[i + 1], color);
    }
    if (closed) {
        line_3d(pts.back(), pts.front(), color);
    }
}

void Renderer::point_3d(Vec3 p, const Color& color, float radius) {
    const Vec3 px{p.x + radius, p.y, p.z};
    const Vec3 nx{p.x - radius, p.y, p.z};
    const Vec3 py{p.x, p.y + radius, p.z};
    const Vec3 ny{p.x, p.y - radius, p.z};
    const Vec3 pz{p.x, p.y, p.z + radius};
    const Vec3 nz{p.x, p.y, p.z - radius};

    m_impl->push_flat_tri(py, pz, px, color, true);
    m_impl->push_flat_tri(py, px, nz, color, true);
    m_impl->push_flat_tri(py, nz, nx, color, true);
    m_impl->push_flat_tri(py, nx, pz, color, true);
    m_impl->push_flat_tri(ny, px, pz, color, true);
    m_impl->push_flat_tri(ny, nz, px, color, true);
    m_impl->push_flat_tri(ny, nx, nz, color, true);
    m_impl->push_flat_tri(ny, pz, nx, color, true);
}

void Renderer::points_3d(const std::vector<Vec3>& pts, const Color& color, float radius) {
    for (const Vec3& p : pts) {
        point_3d(p, color, radius);
    }
}

void Renderer::triangle_3d(Vec3 a, Vec3 b, Vec3 c, const Color& color, bool lit) {
    m_impl->push_flat_tri(a, b, c, color, lit);
}

void Renderer::box_3d(Vec3 center, Vec3 size, const Color& color, bool filled, bool lit) {
    box_3d(center, size, {0.0f, 0.0f, 0.0f}, color, filled, lit);
}

void Renderer::box_3d(Vec3 center, Vec3 size, Vec3 euler_rad, const Color& color, bool filled, bool lit) {
    const float hx = size.x * 0.5f;
    const float hy = size.y * 0.5f;
    const float hz = size.z * 0.5f;

    const Vec3 local[8] = {
        {-hx, -hy, -hz}, {hx, -hy, -hz}, {hx, hy, -hz}, {-hx, hy, -hz}, {-hx, -hy, hz}, {hx, -hy, hz}, {hx, hy, hz}, {-hx, hy, hz},
    };

    Vec3 p[8];
    for (int i = 0; i < 8; ++i) {
        p[i] = add(center, rotate_euler(local[i], euler_rad));
    }

    if (filled) {
        auto quad = [&](int i0, int i1, int i2, int i3, Vec3 local_n) {
            const Vec3 n = rotate_euler(local_n, euler_rad);
            m_impl->push_tri(p[i0], p[i1], p[i2], n, n, n, color, lit);
            m_impl->push_tri(p[i0], p[i2], p[i3], n, n, n, color, lit);
        };
        quad(0, 3, 2, 1, {0, 0, -1});
        quad(4, 5, 6, 7, {0, 0, 1});
        quad(0, 4, 7, 3, {-1, 0, 0});
        quad(1, 2, 6, 5, {1, 0, 0});
        quad(0, 1, 5, 4, {0, -1, 0});
        quad(3, 7, 6, 2, {0, 1, 0});
    } else {
        line_3d(p[0], p[1], color);
        line_3d(p[1], p[2], color);
        line_3d(p[2], p[3], color);
        line_3d(p[3], p[0], color);
        line_3d(p[4], p[5], color);
        line_3d(p[5], p[6], color);
        line_3d(p[6], p[7], color);
        line_3d(p[7], p[4], color);
        line_3d(p[0], p[4], color);
        line_3d(p[1], p[5], color);
        line_3d(p[2], p[6], color);
        line_3d(p[3], p[7], color);
    }
}

void Renderer::sphere_3d(Vec3 center, float radius, const Color& color, bool filled, int slices, int stacks) {
    const int sl = std::max(slices, 6);
    const int st = std::max(stacks, 4);
    const float pi = 3.141592653589793f;
    const float two_pi = 6.283185307179586f;

    auto vert_at = [&](float theta, float phi) -> std::pair<Vec3, Vec3> {
        const float sin_p = std::sin(phi);
        const Vec3 n{sin_p * std::cos(theta), std::cos(phi), sin_p * std::sin(theta)};
        const Vec3 p{center.x + radius * n.x, center.y + radius * n.y, center.z + radius * n.z};
        return {p, n};
    };

    for (int i = 0; i < st; ++i) {
        const float phi0 = pi * static_cast<float>(i) / static_cast<float>(st);
        const float phi1 = pi * static_cast<float>(i + 1) / static_cast<float>(st);

        for (int j = 0; j < sl; ++j) {
            const float th0 = two_pi * static_cast<float>(j) / static_cast<float>(sl);
            const float th1 = two_pi * static_cast<float>(j + 1) / static_cast<float>(sl);

            auto [p00, n00] = vert_at(th0, phi0);
            auto [p10, n10] = vert_at(th1, phi0);
            auto [p01, n01] = vert_at(th0, phi1);
            auto [p11, n11] = vert_at(th1, phi1);

            if (filled) {
                if (i > 0) {
                    m_impl->push_tri(p00, p10, p11, n00, n10, n11, color, true);
                }
                if (i + 1 < st) {
                    m_impl->push_tri(p00, p11, p01, n00, n11, n01, color, true);
                }
            } else {
                line_3d(p00, p10, color);
                line_3d(p00, p01, color);
            }
        }
    }
}

void Renderer::cylinder_3d(Vec3 a, Vec3 b, float radius, const Color& color, bool filled, int segments) {
    const Vec3 diff = sub(b, a);
    const float len = std::sqrt(dot(diff, diff));
    if (len <= 1e-6f) {
        return;
    }

    const Vec3 dir = scale(diff, 1.0f / len);
    const Vec3 ref = std::abs(dir.y) < 0.9f ? Vec3{0.0f, 1.0f, 0.0f} : Vec3{1.0f, 0.0f, 0.0f};
    const Vec3 u = normalize(cross(dir, ref));
    const Vec3 v = cross(dir, u);
    const Vec3 neg_dir{-dir.x, -dir.y, -dir.z};

    const int segs = std::max(segments, 6);
    const float two_pi = 6.283185307179586f;

    for (int i = 0; i < segs; ++i) {
        const float ang0 = two_pi * static_cast<float>(i) / static_cast<float>(segs);
        const float ang1 = two_pi * static_cast<float>(i + 1) / static_cast<float>(segs);

        const Vec3 n0 = add(scale(u, std::cos(ang0)), scale(v, std::sin(ang0)));
        const Vec3 n1 = add(scale(u, std::cos(ang1)), scale(v, std::sin(ang1)));

        const Vec3 p0a = add(a, scale(n0, radius));
        const Vec3 p1a = add(a, scale(n1, radius));
        const Vec3 p0b = add(b, scale(n0, radius));
        const Vec3 p1b = add(b, scale(n1, radius));

        if (filled) {
            m_impl->push_tri(p0a, p1a, p1b, n0, n1, n1, color, true);
            m_impl->push_tri(p0a, p1b, p0b, n0, n1, n0, color, true);
            m_impl->push_tri(a, p1a, p0a, neg_dir, neg_dir, neg_dir, color, true);
            m_impl->push_tri(b, p0b, p1b, dir, dir, dir, color, true);
        } else {
            line_3d(p0a, p1a, color);
            line_3d(p0b, p1b, color);
            line_3d(p0a, p0b, color);
        }
    }
}

void Renderer::arrow_3d(Vec3 a, Vec3 b, const Color& color, float head_length) {
    line_3d(a, b, color);

    const Vec3 diff = sub(b, a);
    const float len = std::sqrt(dot(diff, diff));
    if (len <= 1e-6f) {
        return;
    }

    const Vec3 dir = scale(diff, 1.0f / len);
    const Vec3 ref = std::abs(dir.y) < 0.9f ? Vec3{0.0f, 1.0f, 0.0f} : Vec3{1.0f, 0.0f, 0.0f};
    const Vec3 u = normalize(cross(dir, ref));
    const Vec3 v = cross(dir, u);

    const float h = std::min(head_length, len * 0.4f);
    const float r = h * 0.35f;
    const Vec3 base = sub(b, scale(dir, h));

    constexpr int segs = 10;
    const float two_pi = 6.283185307179586f;
    for (int i = 0; i < segs; ++i) {
        const float a0 = two_pi * static_cast<float>(i) / static_cast<float>(segs);
        const float a1 = two_pi * static_cast<float>(i + 1) / static_cast<float>(segs);
        const Vec3 p0 = add(base, add(scale(u, r * std::cos(a0)), scale(v, r * std::sin(a0))));
        const Vec3 p1 = add(base, add(scale(u, r * std::cos(a1)), scale(v, r * std::sin(a1))));
        m_impl->push_flat_tri(b, p0, p1, color, true);
    }
}

void Renderer::mesh_3d(const std::vector<Vec3>& positions, const std::vector<Vec3>& normals, const std::vector<std::uint32_t>& indices, const Color& color) {
    const bool has_normals = (normals.size() == positions.size());
    for (std::size_t i = 0; i + 2 < indices.size(); i += 3) {
        const auto i0 = indices[i];
        const auto i1 = indices[i + 1];
        const auto i2 = indices[i + 2];
        if (i0 >= positions.size() || i1 >= positions.size() || i2 >= positions.size()) {
            continue;
        }
        if (has_normals) {
            m_impl->push_tri(positions[i0], positions[i1], positions[i2], normals[i0], normals[i1], normals[i2], color, true);
        } else {
            m_impl->push_flat_tri(positions[i0], positions[i1], positions[i2], color, true);
        }
    }
}

void Renderer::quadratic_bezier_3d(Vec3 p0, Vec3 p1, Vec3 p2, const Color& color, int segments) {
    const int segs = std::max(segments, 4);
    auto& pts = m_impl->scratch_pts_3d;
    pts.clear();
    pts.reserve(static_cast<std::size_t>(segs + 1));
    for (int i = 0; i <= segs; ++i) {
        const float t = static_cast<float>(i) / static_cast<float>(segs);
        const float u = 1.0f - t;
        pts.push_back({
            u * u * p0.x + 2.0f * u * t * p1.x + t * t * p2.x,
            u * u * p0.y + 2.0f * u * t * p1.y + t * t * p2.y,
            u * u * p0.z + 2.0f * u * t * p1.z + t * t * p2.z,
        });
    }
    polyline_3d(pts, color, false);
}

void Renderer::cubic_bezier_3d(Vec3 p0, Vec3 p1, Vec3 p2, Vec3 p3, const Color& color, int segments) {
    const int segs = std::max(segments, 4);
    auto& pts = m_impl->scratch_pts_3d;
    pts.clear();
    pts.reserve(static_cast<std::size_t>(segs + 1));
    for (int i = 0; i <= segs; ++i) {
        const float t = static_cast<float>(i) / static_cast<float>(segs);
        const float u = 1.0f - t;
        pts.push_back({
            u * u * u * p0.x + 3.0f * u * u * t * p1.x + 3.0f * u * t * t * p2.x + t * t * t * p3.x,
            u * u * u * p0.y + 3.0f * u * u * t * p1.y + 3.0f * u * t * t * p2.y + t * t * t * p3.y,
            u * u * u * p0.z + 3.0f * u * u * t * p1.z + 3.0f * u * t * t * p2.z + t * t * t * p3.z,
        });
    }
    polyline_3d(pts, color, false);
}

void Renderer::catmull_rom_3d(const std::vector<Vec3>& control_points, const Color& color, int segments_per_span, bool closed) {
    const std::size_t n = control_points.size();
    if (n < 2) {
        return;
    }
    const int segs = std::max(segments_per_span, 2);

    auto at = [&](int i) -> Vec3 {
        if (closed) {
            const int m = static_cast<int>(n);
            return control_points[static_cast<std::size_t>((i % m + m) % m)];
        }
        return control_points[static_cast<std::size_t>(std::clamp(i, 0, static_cast<int>(n) - 1))];
    };

    auto& pts = m_impl->scratch_pts_3d;
    pts.clear();
    const int spans = closed ? static_cast<int>(n) : static_cast<int>(n) - 1;
    pts.reserve(static_cast<std::size_t>(spans * segs + (closed ? 0 : 1)));

    for (int s = 0; s < spans; ++s) {
        const Vec3 p0 = at(s - 1);
        const Vec3 p1 = at(s);
        const Vec3 p2 = at(s + 1);
        const Vec3 p3 = at(s + 2);
        const int i_start = (s == 0) ? 0 : 1;
        const int i_end = (closed && s == spans - 1) ? (segs - 1) : segs;
        for (int i = i_start; i <= i_end; ++i) {
            const float t = static_cast<float>(i) / static_cast<float>(segs);
            pts.push_back(catmull_rom_eval(p0, p1, p2, p3, t));
        }
    }
    polyline_3d(pts, color, closed);
}

void Renderer::surface_3d(const std::vector<float>& ys, int nx, int nz, float x_min, float x_max, float z_min, float z_max, bool wireframe, Colormap cmap) {
    if (nx < 2 || nz < 2) {
        return;
    }
    const std::size_t total = static_cast<std::size_t>(nx) * static_cast<std::size_t>(nz);
    if (ys.size() < total) {
        return;
    }

    float y_min = ys[0];
    float y_max = ys[0];
    for (std::size_t i = 1; i < total; ++i) {
        y_min = std::min(y_min, ys[i]);
        y_max = std::max(y_max, ys[i]);
    }
    const float y_span = y_max - y_min;

    const float dx = (x_max - x_min) / static_cast<float>(nx - 1);
    const float dz = (z_max - z_min) / static_cast<float>(nz - 1);

    auto at = [&](int ix, int iz) -> std::size_t {
        return static_cast<std::size_t>(iz) * static_cast<std::size_t>(nx) + static_cast<std::size_t>(ix);
    };

    auto pos_at = [&](int ix, int iz) -> Vec3 {
        return {x_min + static_cast<float>(ix) * dx, ys[at(ix, iz)], z_min + static_cast<float>(iz) * dz};
    };

    auto col_at = [&](int ix, int iz) -> Color {
        const float t = y_span > 1e-6f ? (ys[at(ix, iz)] - y_min) / y_span : 0.5f;
        return colormap_sample(cmap, t);
    };

    auto norm_at = [&](int ix, int iz) -> Vec3 {
        const int ix0 = std::max(0, ix - 1);
        const int ix1 = std::min(nx - 1, ix + 1);
        const int iz0 = std::max(0, iz - 1);
        const int iz1 = std::min(nz - 1, iz + 1);
        const float spanx = static_cast<float>(ix1 - ix0) * dx;
        const float spanz = static_cast<float>(iz1 - iz0) * dz;
        const float dh_dx = std::abs(spanx) > 1e-6f ? (ys[at(ix1, iz)] - ys[at(ix0, iz)]) / spanx : 0.0f;
        const float dh_dz = std::abs(spanz) > 1e-6f ? (ys[at(ix, iz1)] - ys[at(ix, iz0)]) / spanz : 0.0f;
        return normalize({-dh_dx, 1.0f, -dh_dz});
    };

    for (int iz = 0; iz < nz - 1; ++iz) {
        for (int ix = 0; ix < nx - 1; ++ix) {
            const Vec3 p00 = pos_at(ix, iz);
            const Vec3 p10 = pos_at(ix + 1, iz);
            const Vec3 p01 = pos_at(ix, iz + 1);
            const Vec3 p11 = pos_at(ix + 1, iz + 1);
            const Color c00 = col_at(ix, iz);
            const Color c10 = col_at(ix + 1, iz);
            const Color c01 = col_at(ix, iz + 1);
            const Color c11 = col_at(ix + 1, iz + 1);

            if (wireframe) {
                line_3d(p00, p10, c00);
                line_3d(p00, p01, c00);
                if (ix == nx - 2) {
                    line_3d(p10, p11, c10);
                }
                if (iz == nz - 2) {
                    line_3d(p01, p11, c01);
                }
            } else {
                const Vec3 n00 = norm_at(ix, iz);
                const Vec3 n10 = norm_at(ix + 1, iz);
                const Vec3 n01 = norm_at(ix, iz + 1);
                const Vec3 n11 = norm_at(ix + 1, iz + 1);
                m_impl->push_tri_colored(p00, p01, p11, n00, n01, n11, c00, c01, c11, true);
                m_impl->push_tri_colored(p00, p11, p10, n00, n11, n10, c00, c11, c10, true);
            }
        }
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
    arrow_3d({0.0f, 0.0f, 0.0f}, {length, 0.0f, 0.0f}, Color::red(), length * 0.12f);
    arrow_3d({0.0f, 0.0f, 0.0f}, {0.0f, length, 0.0f}, Color::green(), length * 0.12f);
    arrow_3d({0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, length}, Color::blue(), length * 0.12f);
}

void Renderer::label_3d(Vec3 pos, std::string_view text, const Color& color) {
    m_impl->push_label(pos, text, color);
}

void Renderer::flush() {
    m_impl->flush();
}

} // namespace viz
