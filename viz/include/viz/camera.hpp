#pragma once

#include "viz/types.hpp"

namespace viz {

    class Window;

    struct Camera2D {
        Vec2 center = {0.0f, 0.0f};
        float view_height = 10.0f; // world units visible vertically

        void pan(Vec2 screen_delta, int viewport_w, int viewport_h);
        void zoom(float factor);
        void handle_input(const Window &window);

        Vec2 screen_to_world(Vec2 screen_pos, int viewport_w, int viewport_h) const;
    };

    struct Camera3D {
        Vec3 target = {0.0f, 0.0f, 0.0f};
        float distance = 12.0f;
        float yaw = 0.65f;   // radians
        float pitch = 0.45f; // radians
        float fov_deg = 45.0f;
        float near_z = 0.05f;
        float far_z = 500.0f;

        void orbit(float delta_yaw, float delta_pitch);
        void pan(float dx, float dy);
        void zoom(float factor);
        void handle_input(const Window &window);

        Ray3 screen_to_ray(Vec2 screen_pos, int viewport_w, int viewport_h) const;
    };

} // namespace viz
