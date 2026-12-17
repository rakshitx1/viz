#include "viz/camera.hpp"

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

} // namespace viz
