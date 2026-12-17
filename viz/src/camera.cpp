#include "viz/camera.hpp"
#include "viz/ui.hpp"
#include "viz/window.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace viz {

    bool Ray3::intersect_plane(Vec3 plane_point, Vec3 plane_normal, Vec3 &out_hit) const {
        const float denom = dir.x * plane_normal.x + dir.y * plane_normal.y + dir.z * plane_normal.z;
        if (std::abs(denom) <= 1e-6f) {
            return false;
        }
        const Vec3 diff{plane_point.x - origin.x, plane_point.y - origin.y, plane_point.z - origin.z};
        const float t = (diff.x * plane_normal.x + diff.y * plane_normal.y + diff.z * plane_normal.z) / denom;
        if (t < 0.0f) {
            return false;
        }
        out_hit = {origin.x + dir.x * t, origin.y + dir.y * t, origin.z + dir.z * t};
        return true;
    }

    bool Ray3::intersect_y_plane(float y, Vec3 &out_hit) const { return intersect_plane({0.0f, y, 0.0f}, {0.0f, 1.0f, 0.0f}, out_hit); }

    bool Ray3::intersect_box(Vec3 min_pt, Vec3 max_pt, float &out_t) const {
        float t_min = 0.0f;
        float t_max = 1e30f;

        auto slab = [&](float orig, float d, float lo, float hi) -> bool {
            if (std::abs(d) <= 1e-8f) {
                return orig >= lo && orig <= hi;
            }
            const float inv = 1.0f / d;
            float t0 = (lo - orig) * inv;
            float t1 = (hi - orig) * inv;
            if (t0 > t1) {
                std::swap(t0, t1);
            }
            t_min = std::max(t_min, t0);
            t_max = std::min(t_max, t1);
            return t_min <= t_max;
        };

        if (!slab(origin.x, dir.x, min_pt.x, max_pt.x)) {
            return false;
        }
        if (!slab(origin.y, dir.y, min_pt.y, max_pt.y)) {
            return false;
        }
        if (!slab(origin.z, dir.z, min_pt.z, max_pt.z)) {
            return false;
        }

        out_t = t_min;
        return true;
    }

    bool Ray3::intersect_sphere(Vec3 center, float radius, float &out_t) const {
        const Vec3 oc{origin.x - center.x, origin.y - center.y, origin.z - center.z};
        const float a = dir.x * dir.x + dir.y * dir.y + dir.z * dir.z;
        const float b = oc.x * dir.x + oc.y * dir.y + oc.z * dir.z;
        const float c = (oc.x * oc.x + oc.y * oc.y + oc.z * oc.z) - radius * radius;
        const float disc = b * b - a * c;
        if (disc < 0.0f || a <= 1e-8f) {
            return false;
        }
        const float sqrt_d = std::sqrt(disc);
        float t = (-b - sqrt_d) / a;
        if (t < 0.0f) {
            t = (-b + sqrt_d) / a;
        }
        if (t < 0.0f) {
            return false;
        }
        out_t = t;
        return true;
    }

    void Camera2D::pan(Vec2 screen_delta, int viewport_w, int viewport_h) {
        if (viewport_h <= 0 || viewport_w <= 0) {
            return;
        }
        const float world_per_pixel = view_height / static_cast<float>(viewport_h);
        center.x -= screen_delta.x * world_per_pixel;
        center.y += screen_delta.y * world_per_pixel; // screen Y is down, world Y is up
    }

    void Camera2D::zoom(float factor) {
        if (factor > 0.0f) {
            view_height = std::clamp(view_height * factor, 0.01f, 10000.0f);
        }
    }

    void Camera2D::handle_input(const Window &window) {
        if (ui::want_capture_mouse()) {
            return;
        }
        const Vec2 delta = window.mouse_delta();
        const float scroll = window.scroll_delta();

        if (window.mouse_down(MouseButton::Left) || window.mouse_down(MouseButton::Right)) {
            pan(delta, window.width(), window.height());
        }
        if (scroll != 0.0f) {
            zoom(scroll > 0.0f ? 0.9f : 1.1f);
        }
    }

    Vec2 Camera2D::screen_to_world(Vec2 screen_pos, int viewport_w, int viewport_h) const {
        if (viewport_w <= 0 || viewport_h <= 0) {
            return center;
        }
        const float aspect = static_cast<float>(viewport_w) / static_cast<float>(viewport_h);
        const float ndc_x = (2.0f * screen_pos.x / static_cast<float>(viewport_w)) - 1.0f;
        const float ndc_y = 1.0f - (2.0f * screen_pos.y / static_cast<float>(viewport_h));
        const float half_h = view_height * 0.5f;
        const float half_w = half_h * aspect;
        return {center.x + ndc_x * half_w, center.y + ndc_y * half_h};
    }

    void Camera3D::orbit(float delta_yaw, float delta_pitch) {
        yaw -= delta_yaw;
        pitch = std::clamp(pitch + delta_pitch, -1.55f, 1.55f);
    }

    void Camera3D::pan(float dx, float dy) {
        const float cy = std::cos(yaw);
        const float sy = std::sin(yaw);
        const float cp = std::cos(pitch);
        const float sp = std::sin(pitch);

        // Camera basis vectors in right-handed world space (+Y up)
        const Vec3 right{cy, 0.0f, -sy};
        const Vec3 up{-sp * sy, cp, -sp * cy};

        const float scale = distance * 0.0015f;
        target.x += (-right.x * dx + up.x * dy) * scale;
        target.y += (-right.y * dx + up.y * dy) * scale;
        target.z += (-right.z * dx + up.z * dy) * scale;
    }

    void Camera3D::zoom(float factor) {
        if (factor > 0.0f) {
            distance = std::clamp(distance * factor, 0.1f, 1000.0f);
        }
    }

    void Camera3D::handle_input(const Window &window) {
        if (ui::want_capture_mouse()) {
            return;
        }
        const Vec2 delta = window.mouse_delta();
        const float scroll = window.scroll_delta();

        if (window.mouse_down(MouseButton::Left)) {
            orbit(delta.x * 0.006f, delta.y * 0.006f);
        }
        if (window.mouse_down(MouseButton::Right) || window.mouse_down(MouseButton::Middle)) {
            pan(delta.x, delta.y);
        }
        if (scroll != 0.0f) {
            zoom(scroll > 0.0f ? 0.9f : 1.1f);
        }
    }

    Ray3 Camera3D::screen_to_ray(Vec2 screen_pos, int viewport_w, int viewport_h) const {
        const float cp = std::cos(pitch);
        const Vec3 eye{target.x + distance * cp * std::sin(yaw), target.y + distance * std::sin(pitch), target.z + distance * cp * std::cos(yaw)};
        if (viewport_w <= 0 || viewport_h <= 0) {
            return {eye, {0.0f, 0.0f, -1.0f}};
        }

        auto norm = [](Vec3 v) -> Vec3 {
            const float len = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
            return len > 1e-6f ? Vec3{v.x / len, v.y / len, v.z / len} : Vec3{0.0f, 0.0f, -1.0f};
        };
        auto cross = [](Vec3 a, Vec3 b) -> Vec3 { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; };

        const Vec3 fwd = norm({target.x - eye.x, target.y - eye.y, target.z - eye.z});
        const Vec3 right = norm(cross(fwd, {0.0f, 1.0f, 0.0f}));
        const Vec3 up = cross(right, fwd);

        const float aspect = static_cast<float>(viewport_w) / static_cast<float>(viewport_h);
        const float ndc_x = (2.0f * screen_pos.x / static_cast<float>(viewport_w)) - 1.0f;
        const float ndc_y = 1.0f - (2.0f * screen_pos.y / static_cast<float>(viewport_h));
        const float tan_half_fov = std::tan((fov_deg * 0.017453292519943295f) * 0.5f);
        const float vx = ndc_x * aspect * tan_half_fov;
        const float vy = ndc_y * tan_half_fov;

        const Vec3 ray_dir = norm({fwd.x + right.x * vx + up.x * vy, fwd.y + right.y * vx + up.y * vy, fwd.z + right.z * vx + up.z * vy});
        return {eye, ray_dir};
    }

} // namespace viz
