#pragma once

#include "viz/camera.hpp"
#include "viz/renderer.hpp"
#include "viz/types.hpp"
#include "viz/window.hpp"

#include <string>

namespace viz {

    struct AppDesc {
        std::string title = "Viz";
        int width = 1280;
        int height = 720;
        Backend backend = Backend::Vulkan;
        bool vsync = true;
        float ui_scale = 2.0f;
        Color bg_color = {0.09f, 0.10f, 0.13f, 1.0f};
    };

    class App {
    public:
        App();
        explicit App(const AppDesc &desc);
        explicit App(std::string title, int width = 1920, int height = 1080);
        ~App();

        App(const App &) = delete;
        App &operator=(const App &) = delete;

        // Presents the previous frame (if any), polls events, updates camera input,
        // begins the new frame, and returns false when the window is closed.
        bool step();

        void set_2d(bool enabled = true);
        bool is_2d() const { return m_is_2d; }

        void set_auto_camera(bool enabled);
        void reset_camera();

        Vec2 mouse_world_2d() const;
        Ray3 mouse_ray_3d() const;

        float dt() const { return m_window.dt(); }
        float elapsed() const { return m_elapsed; }

        Window &window() { return m_window; }
        Renderer &renderer() { return m_renderer; }
        Camera2D &camera_2d() { return m_cam2d; }
        Camera3D &camera_3d() { return m_cam3d; }

    private:
        Window m_window;
        Renderer m_renderer;
        Camera2D m_cam2d;
        Camera3D m_cam3d;
        Color m_bg_color;
        bool m_is_2d = false;
        bool m_auto_camera = true;
        bool m_in_frame = false;
        float m_elapsed = 0.0f;

    public:
        Renderer &draw;
    };

} // namespace viz
