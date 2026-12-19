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
        GpuPreference gpu = GpuPreference::Auto;
        int gpu_index = -1; // >= 0 overrides `gpu` with an exact Vulkan adapter index
        bool vsync = true;
        bool fullscreen = false;
        float ui_scale = 2.0f;
        Color bg_color = {0.09f, 0.10f, 0.13f, 1.0f};
        bool show_capture_ui = true;
        bool capture_include_ui = true;
        Key screenshot_key = Key::F12;
        Key record_key = Key::F9;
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

        // Photo & Video capture (empty path auto-names "<exe>_<timestamp>.png"/".mp4")
        std::string save_screenshot(const std::string &path = "");
        std::string save_screenshot(const std::string &path, bool include_ui);
        bool start_recording(const std::string &path = "", const VideoDesc &desc = {});
        void stop_recording();
        bool is_recording() const;

        void set_show_capture_ui(bool enabled) { m_show_capture_ui = enabled; }
        bool show_capture_ui() const { return m_show_capture_ui; }
        void draw_capture_controls();

        Vec2 mouse_world_2d() const;
        Ray3 mouse_ray_3d() const;

        float dt() const { return m_window.dt(); }
        float elapsed() const { return m_elapsed; }

        Window &window() { return m_window; }
        Renderer &renderer() { return m_renderer; }
        Camera2D &camera_2d() { return m_cam2d; }
        Camera3D &camera_3d() { return m_cam3d; }

    private:
        void finish_frame();

        Window m_window;
        Renderer m_renderer;
        Camera2D m_cam2d;
        Camera3D m_cam3d;
        Color m_bg_color;
        bool m_is_2d = false;
        bool m_auto_camera = true;
        bool m_in_frame = false;
        float m_elapsed = 0.0f;

        bool m_show_capture_ui = true;
        bool m_capture_include_ui = true;
        Key m_screenshot_key = Key::F12;
        Key m_record_key = Key::F9;
        std::string m_last_capture_msg;
        float m_capture_toast_timer = 0.0f;

    public:
        Renderer &draw;
    };

} // namespace vizs
