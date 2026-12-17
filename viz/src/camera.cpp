#include "viz/camera.hpp"
#include "viz/ui.hpp"
#include "viz/window.hpp"

#include <algorithm>
#include <cmath>

namespace viz {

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

void Camera2D::handle_input(const Window& window) {
    if (ui::want_capture_mouse()) {
        return;
    }
    const Vec2  delta  = window.mouse_delta();
    const float scroll = window.scroll_delta();

    if (window.mouse_down(MouseButton::Left) || window.mouse_down(MouseButton::Right)) {
        pan(delta, window.width(), window.height());
    }
    if (scroll != 0.0f) {
        zoom(scroll > 0.0f ? 0.9f : 1.1f);
    }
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

void Camera3D::handle_input(const Window& window) {
    if (ui::want_capture_mouse()) {
        return;
    }
    const Vec2  delta  = window.mouse_delta();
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

} // namespace viz
