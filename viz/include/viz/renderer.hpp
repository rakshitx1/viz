#pragma once

#include "viz/camera.hpp"
#include "viz/types.hpp"
#include "viz/window.hpp"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

namespace viz {

enum class TextureFilter { Linear, Nearest };

class Texture {
public:
    Texture();
    Texture(Window& window, int width, int height, const std::uint8_t* rgba_pixels, TextureFilter filter = TextureFilter::Linear);
    ~Texture();

    Texture(const Texture&) = delete;
    Texture& operator=(const Texture&) = delete;
    Texture(Texture&&) noexcept;
    Texture& operator=(Texture&&) noexcept;

    void update(const std::uint8_t* rgba_pixels);
    int width() const;
    int height() const;
    TextureFilter filter() const;
    bool valid() const;

private:
    friend class Renderer;
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

struct PlotAxesDesc {
    std::string title;
    std::string x_label;
    std::string y_label;
    int x_ticks = 6;
    int y_ticks = 6;
    bool show_grid = true;
    Color axis_color = Color::gray(0.65f);
    Color grid_color = {0.22f, 0.24f, 0.29f, 0.7f};
    Color text_color = Color::white();
};

class Renderer {
public:
    explicit Renderer(Window& window);
    ~Renderer();

    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;
    Renderer(Renderer&&) noexcept;
    Renderer& operator=(Renderer&&) noexcept;

    // Selects projection + depth mode (flushes any previously queued geometry first)
    void set_camera(const Camera3D& cam);
    void set_camera(const Camera2D& cam);

    // 2D primitives (XY plane, z = 0)
    // If thickness > 0, lines are drawn as world-space quads so thick lines work on Vulkan & OpenGL.
    void line_2d(Vec2 a, Vec2 b, const Color& color = Color::white(), float thickness = 0.0f);
    void polyline_2d(const std::vector<Vec2>& pts, const Color& color = Color::white(), float thickness = 0.0f, bool closed = false);
    void point_2d(Vec2 p, const Color& color = Color::white(), float radius = 0.08f);
    void points_2d(const std::vector<Vec2>& pts, const Color& color = Color::white(), float radius = 0.08f);
    void arrow_2d(Vec2 a, Vec2 b, const Color& color = Color::white(), float thickness = 0.0f, float head_size = 0.25f);
    // Axis-aligned rectangle from [min_pt, max_pt]; use box_2d for center/size/angle
    void rect_2d(Vec2 min_pt, Vec2 max_pt, const Color& color, bool filled = false);
    void box_2d(Vec2 center, Vec2 size, float angle_rad = 0.0f, const Color& color = Color::white(), bool filled = false);
    void circle_2d(Vec2 center, float radius, const Color& color, bool filled = false, int segments = 32);
    void plot_2d(const std::vector<float>& ys, float x_min, float x_max, const Color& color = Color::cyan(), float thickness = 0.0f);

    template <typename Func, std::enable_if_t<std::is_invocable_v<Func&, float>, int> = 0>
    void plot_2d(Func&& fn, float x_min, float x_max, int samples = 160, const Color& color = Color::cyan(), float thickness = 0.0f) {
        if (samples < 2) {
            return;
        }
        std::vector<float> ys;
        ys.reserve(static_cast<std::size_t>(samples));
        const float span = x_max - x_min;
        for (int i = 0; i < samples; ++i) {
            const float frac = static_cast<float>(i) / static_cast<float>(samples - 1);
            ys.push_back(static_cast<float>(fn(x_min + frac * span)));
        }
        plot_2d(ys, x_min, x_max, color, thickness);
    }

    // 2D Parametric Curves & Splines
    template <typename Func, std::enable_if_t<std::is_invocable_r_v<Vec2, Func&, float>, int> = 0>
    void curve_2d(Func&& fn, float t_min = 0.0f, float t_max = 1.0f, int samples = 64, const Color& color = Color::white(), float thickness = 0.0f, bool closed = false) {
        if (samples < 2) {
            return;
        }
        std::vector<Vec2> pts;
        pts.reserve(static_cast<std::size_t>(samples));
        const float span = t_max - t_min;
        const int denom = closed ? samples : (samples - 1);
        for (int i = 0; i < samples; ++i) {
            const float frac = static_cast<float>(i) / static_cast<float>(denom);
            pts.push_back(fn(t_min + frac * span));
        }
        polyline_2d(pts, color, thickness, closed);
    }

    void quadratic_bezier_2d(Vec2 p0, Vec2 p1, Vec2 p2, const Color& color = Color::white(), float thickness = 0.0f, int segments = 32);
    void cubic_bezier_2d(Vec2 p0, Vec2 p1, Vec2 p2, Vec2 p3, const Color& color = Color::white(), float thickness = 0.0f, int segments = 48);
    void catmull_rom_2d(const std::vector<Vec2>& control_points, const Color& color = Color::white(), float thickness = 0.0f, int segments_per_span = 24, bool closed = false);

    // Textures & GPU-accelerated 2D images
    void image_2d(const Texture& tex, Vec2 min_pt, Vec2 max_pt, const Color& tint = Color::white());
    void image_2d(const Texture& tex, Vec2 center, Vec2 size, float angle_rad, const Color& tint = Color::white());
    void imshow_2d(const std::uint8_t* rgba_pixels, int width, int height, Vec2 min_pt, Vec2 max_pt, TextureFilter filter = TextureFilter::Nearest);
    void imshow_2d(const std::vector<float>& values, int cols, int rows, Vec2 min_pt, Vec2 max_pt, Colormap cmap = Colormap::Viridis, float v_min = 0.0f, float v_max = 0.0f,
                   TextureFilter filter = TextureFilter::Linear);

    // Row-major scalar heatmap (if v_min >= v_max, range is computed automatically)
    void heatmap_2d(const std::vector<float>& values, int cols, int rows, Vec2 min_pt, Vec2 max_pt, float v_min = 0.0f, float v_max = 0.0f, Colormap cmap = Colormap::Classic);
    void cells_2d(const std::vector<Color>& cells, int cols, int rows, Vec2 min_pt, Vec2 max_pt);

    // 2D Plot chrome (axes, nice-number ticks, labels, colorbar)
    void plot_axes_2d(Vec2 min_pt, Vec2 max_pt, const PlotAxesDesc& desc = {});
    void colorbar_2d(Vec2 min_pt, Vec2 max_pt, Colormap cmap = Colormap::Viridis, float v_min = 0.0f, float v_max = 1.0f, std::string_view label = "", int ticks = 5);

    template <typename Func, std::enable_if_t<std::is_invocable_v<Func&, float, float>, int> = 0>
    void vector_field_2d(Func&& fn, Vec2 min_pt, Vec2 max_pt, int nx = 14, int ny = 14, float arrow_scale = 0.35f, const Color& color = Color::cyan()) {
        if (nx < 1 || ny < 1) {
            return;
        }
        const float dx = nx > 1 ? (max_pt.x - min_pt.x) / static_cast<float>(nx - 1) : 0.0f;
        const float dy = ny > 1 ? (max_pt.y - min_pt.y) / static_cast<float>(ny - 1) : 0.0f;
        for (int iy = 0; iy < ny; ++iy) {
            const float py = min_pt.y + static_cast<float>(iy) * dy;
            for (int ix = 0; ix < nx; ++ix) {
                const float px = min_pt.x + static_cast<float>(ix) * dx;
                const Vec2 v = fn(px, py);
                const float len = std::sqrt(v.x * v.x + v.y * v.y) * arrow_scale;
                if (len > 1e-5f) {
                    arrow_2d({px, py}, {px + v.x * arrow_scale, py + v.y * arrow_scale}, color, 0.0f, len * 0.28f);
                }
            }
        }
    }

    void grid_2d(float half_extent = 10.0f, float step = 1.0f, const Color& color = {0.22f, 0.24f, 0.29f, 1.0f});
    void axes_2d(float length = 5.0f);
    void label_2d(Vec2 pos, std::string_view text, const Color& color = Color::white());

    // 3D primitives
    void line_3d(Vec3 a, Vec3 b, const Color& color = Color::white());
    void polyline_3d(const std::vector<Vec3>& pts, const Color& color = Color::white(), bool closed = false);
    void point_3d(Vec3 p, const Color& color = Color::white(), float radius = 0.08f);
    void points_3d(const std::vector<Vec3>& pts, const Color& color = Color::white(), float radius = 0.08f);
    void triangle_3d(Vec3 a, Vec3 b, Vec3 c, const Color& color, bool lit = false);
    void box_3d(Vec3 center, Vec3 size, const Color& color, bool filled = false, bool lit = true);
    void box_3d(Vec3 center, Vec3 size, Vec3 euler_rad, const Color& color, bool filled = false, bool lit = true);
    void sphere_3d(Vec3 center, float radius, const Color& color, bool filled = true, int slices = 20, int stacks = 14);
    void cylinder_3d(Vec3 a, Vec3 b, float radius, const Color& color, bool filled = true, int segments = 20);
    void arrow_3d(Vec3 a, Vec3 b, const Color& color = Color::white(), float head_length = 0.25f);
    void mesh_3d(const std::vector<Vec3>& positions, const std::vector<Vec3>& normals, const std::vector<std::uint32_t>& indices, const Color& color);

    // 3D Parametric Curves & Splines
    template <typename Func, std::enable_if_t<std::is_invocable_r_v<Vec3, Func&, float>, int> = 0>
    void curve_3d(Func&& fn, float t_min = 0.0f, float t_max = 1.0f, int samples = 96, const Color& color = Color::white(), bool closed = false) {
        if (samples < 2) {
            return;
        }
        std::vector<Vec3> pts;
        pts.reserve(static_cast<std::size_t>(samples));
        const float span = t_max - t_min;
        const int denom = closed ? samples : (samples - 1);
        for (int i = 0; i < samples; ++i) {
            const float frac = static_cast<float>(i) / static_cast<float>(denom);
            pts.push_back(fn(t_min + frac * span));
        }
        polyline_3d(pts, color, closed);
    }

    void quadratic_bezier_3d(Vec3 p0, Vec3 p1, Vec3 p2, const Color& color = Color::white(), int segments = 32);
    void cubic_bezier_3d(Vec3 p0, Vec3 p1, Vec3 p2, Vec3 p3, const Color& color = Color::white(), int segments = 48);
    void catmull_rom_3d(const std::vector<Vec3>& control_points, const Color& color = Color::white(), int segments_per_span = 24, bool closed = false);

    // Heightfield surface y = f(x, z), row-major [iz * nx + ix]
    void surface_3d(const std::vector<float>& ys, int nx, int nz, float x_min, float x_max, float z_min, float z_max, bool wireframe = false, Colormap cmap = Colormap::Classic);

    template <typename Func, std::enable_if_t<std::is_invocable_v<Func&, float, float>, int> = 0>
    void surface_3d(Func&& fn, float x_min, float x_max, float z_min, float z_max, int nx = 48, int nz = 48, bool wireframe = false, Colormap cmap = Colormap::Classic) {
        if (nx < 2 || nz < 2) {
            return;
        }
        std::vector<float> ys;
        ys.reserve(static_cast<std::size_t>(nx) * static_cast<std::size_t>(nz));
        const float dx = (x_max - x_min) / static_cast<float>(nx - 1);
        const float dz = (z_max - z_min) / static_cast<float>(nz - 1);
        for (int iz = 0; iz < nz; ++iz) {
            const float z = z_min + static_cast<float>(iz) * dz;
            for (int ix = 0; ix < nx; ++ix) {
                const float x = x_min + static_cast<float>(ix) * dx;
                ys.push_back(static_cast<float>(fn(x, z)));
            }
        }
        surface_3d(ys, nx, nz, x_min, x_max, z_min, z_max, wireframe, cmap);
    }

    template <typename Func, std::enable_if_t<std::is_invocable_v<Func&, float, float, float>, int> = 0>
    void vector_field_3d(Func&& fn, Vec3 min_pt, Vec3 max_pt, int nx = 6, int ny = 4, int nz = 6, float arrow_scale = 0.35f, const Color& color = Color::cyan()) {
        if (nx < 1 || ny < 1 || nz < 1) {
            return;
        }
        const float dx = nx > 1 ? (max_pt.x - min_pt.x) / static_cast<float>(nx - 1) : 0.0f;
        const float dy = ny > 1 ? (max_pt.y - min_pt.y) / static_cast<float>(ny - 1) : 0.0f;
        const float dz = nz > 1 ? (max_pt.z - min_pt.z) / static_cast<float>(nz - 1) : 0.0f;
        for (int iz = 0; iz < nz; ++iz) {
            const float pz = min_pt.z + static_cast<float>(iz) * dz;
            for (int iy = 0; iy < ny; ++iy) {
                const float py = min_pt.y + static_cast<float>(iy) * dy;
                for (int ix = 0; ix < nx; ++ix) {
                    const float px = min_pt.x + static_cast<float>(ix) * dx;
                    const Vec3 v = fn(px, py, pz);
                    const float len = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z) * arrow_scale;
                    if (len > 1e-5f) {
                        arrow_3d({px, py, pz}, {px + v.x * arrow_scale, py + v.y * arrow_scale, pz + v.z * arrow_scale}, color, len * 0.28f);
                    }
                }
            }
        }
    }

    void grid_3d(float half_extent = 10.0f, float step = 1.0f, const Color& color = {0.22f, 0.24f, 0.29f, 1.0f});
    void axes_3d(float length = 2.0f);
    void label_3d(Vec3 pos, std::string_view text, const Color& color = Color::white());

    // Uploads and draws all queued primitives for the current camera
    void flush();

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

} // namespace viz
