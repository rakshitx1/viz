#include <viz/viz.hpp>

#include <cmath>

int main() {
    viz::WindowDesc desc;
    desc.title   = "Viz Playground";
    desc.width   = 1280;
    desc.height  = 720;
    desc.backend = viz::Backend::Vulkan;

    viz::Window   window(desc);
    viz::Renderer renderer(window);

    viz::Camera3D cam3d;
    viz::Camera2D cam2d;
    cam2d.view_height = 2.0f; // normalized [-1..1] vertically for overlay demo

    float t = 0.0f;

    while (window.poll_events()) {
        // Mouse controls for 3D camera
        const viz::Vec2 delta = window.mouse_delta();
        if (window.mouse_down(viz::MouseButton::Left)) {
            cam3d.orbit(delta.x * 0.006f, delta.y * 0.006f);
        }
        if (window.mouse_down(viz::MouseButton::Right) || window.mouse_down(viz::MouseButton::Middle)) {
            cam3d.pan(delta.x, delta.y);
        }
        const float scroll = window.scroll_delta();
        if (scroll != 0.0f) {
            cam3d.zoom(scroll > 0.0f ? 0.9f : 1.1f);
        }

        t += 0.016f;

        window.begin_frame({0.09f, 0.10f, 0.13f, 1.0f});

        // 3D pass
        renderer.set_camera(cam3d);
        renderer.grid_3d(10.0f, 1.0f);
        renderer.axes_3d(2.5f);
        renderer.box_3d({0.0f, 0.5f, 0.0f}, {1.0f, 1.0f, 1.0f}, {0.2f, 0.65f, 0.95f, 0.85f}, true);
        renderer.box_3d({0.0f, 0.5f, 0.0f}, {1.02f, 1.02f, 1.02f}, {0.8f, 0.95f, 1.0f, 1.0f}, false);
        renderer.box_3d({std::cos(t) * 3.0f, 0.5f, std::sin(t) * 3.0f}, {0.6f, 0.6f, 0.6f}, {0.95f, 0.5f, 0.2f, 1.0f}, true);
        renderer.flush();

        // 2D overlay pass in top-left corner
        renderer.set_camera(cam2d);
        const float left = -window.aspect();
        renderer.rect_2d({left + 0.05f, 0.72f}, {left + 0.45f, 0.95f}, {0.0f, 0.0f, 0.0f, 0.45f}, true);
        renderer.circle_2d({left + 0.25f, 0.835f}, 0.08f, {0.3f, 0.9f, 0.5f, 1.0f}, false);
        renderer.flush();

        window.end_frame();
    }

    return 0;
}
