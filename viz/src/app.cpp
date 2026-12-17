#include "viz/app.hpp"

#include <chrono>
#include <thread>
#include <utility>

namespace viz {

    namespace {

        WindowDesc make_window_desc(const AppDesc &desc) {
            WindowDesc wd;
            wd.title = desc.title;
            wd.width = desc.width;
            wd.height = desc.height;
            wd.backend = desc.backend;
            wd.vsync = desc.vsync;
            wd.ui_scale = desc.ui_scale;
            return wd;
        }

        AppDesc make_app_desc(std::string title, int width, int height) {
            AppDesc desc;
            desc.title = std::move(title);
            desc.width = width;
            desc.height = height;
            return desc;
        }

    } // namespace

    App::App() : App(AppDesc{}) {}

    App::App(const AppDesc &desc) : m_window(make_window_desc(desc)), m_renderer(m_window), m_bg_color(desc.bg_color), draw(m_renderer) {}

    App::App(std::string title, int width, int height) : App(make_app_desc(std::move(title), width, height)) {}

    App::~App() {
        if (m_in_frame) {
            m_renderer.flush();
            m_window.end_frame();
            m_in_frame = false;
        }
    }

    bool App::step() {
        if (m_in_frame) {
            m_renderer.flush();
            m_window.end_frame();
            m_in_frame = false;
        }

        if (!m_window.poll_events()) {
            return false;
        }

        m_window.begin_frame(m_bg_color);
        while (!m_window.frame_active()) {
            std::this_thread::sleep_for(std::chrono::milliseconds(16));
            if (!m_window.poll_events()) {
                return false;
            }
            m_window.begin_frame(m_bg_color);
        }

        m_elapsed += m_window.dt();

        if (m_is_2d) {
            if (m_auto_camera) {
                m_cam2d.handle_input(m_window);
            }
            m_renderer.set_camera(m_cam2d);
        } else {
            if (m_auto_camera) {
                m_cam3d.handle_input(m_window);
            }
            m_renderer.set_camera(m_cam3d);
        }

        m_in_frame = true;
        return true;
    }

    void App::set_2d(bool enabled) {
        if (m_is_2d == enabled) {
            return;
        }
        m_is_2d = enabled;
        if (m_in_frame) {
            if (m_is_2d) {
                m_renderer.set_camera(m_cam2d);
            } else {
                m_renderer.set_camera(m_cam3d);
            }
        }
    }

    void App::set_auto_camera(bool enabled) { m_auto_camera = enabled; }

    void App::reset_camera() {
        m_cam3d = Camera3D{};
        m_cam2d = Camera2D{};
        if (m_in_frame) {
            if (m_is_2d) {
                m_renderer.set_camera(m_cam2d);
            } else {
                m_renderer.set_camera(m_cam3d);
            }
        }
    }

    Vec2 App::mouse_world_2d() const { return m_cam2d.screen_to_world(m_window.mouse_pos(), m_window.width(), m_window.height()); }

    Ray3 App::mouse_ray_3d() const { return m_cam3d.screen_to_ray(m_window.mouse_pos(), m_window.width(), m_window.height()); }

} // namespace viz
