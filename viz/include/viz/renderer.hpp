#pragma once

#include "viz/camera.hpp"
#include "viz/types.hpp"
#include "viz/window.hpp"

#include <memory>

namespace viz {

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

    // 2D primitives (drawn on XY plane at z = 0)
    void line_2d(Vec2 a, Vec2 b, const Color& color = {1.0f, 1.0f, 1.0f, 1.0f});
    void rect_2d(Vec2 min_pt, Vec2 max_pt, const Color& color, bool filled = false);
    void circle_2d(Vec2 center, float radius, const Color& color, bool filled = false, int segments = 32);
    void grid_2d(float half_extent = 10.0f, float step = 1.0f, const Color& color = {0.22f, 0.24f, 0.29f, 1.0f});

    // 3D primitives
    void line_3d(Vec3 a, Vec3 b, const Color& color = {1.0f, 1.0f, 1.0f, 1.0f});
    void triangle_3d(Vec3 a, Vec3 b, Vec3 c, const Color& color);
    void box_3d(Vec3 center, Vec3 size, const Color& color, bool filled = false);
    void grid_3d(float half_extent = 10.0f, float step = 1.0f, const Color& color = {0.22f, 0.24f, 0.29f, 1.0f});
    void axes_3d(float length = 2.0f);

    // Uploads and draws all queued primitives for the current camera
    void flush();

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

} // namespace viz
