#include "viz/app.hpp"
#include "viz/ui.hpp"

#include <chrono>
#include <cstdio>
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
            wd.backend = desc.backend;
            wd.gpu = desc.gpu;
            wd.gpu_index = desc.gpu_index;
            wd.vsync = desc.vsync;
            wd.fullscreen = desc.fullscreen;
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

    App::App(const AppDesc &desc)
        : m_window(make_window_desc(desc)), m_renderer(m_window), m_bg_color(desc.bg_color), m_show_capture_ui(desc.show_capture_ui), m_capture_include_ui(desc.capture_include_ui),
          m_screenshot_key(desc.screenshot_key), m_record_key(desc.record_key), draw(m_renderer) {}

    App::App(std::string title, int width, int height) : App(make_app_desc(std::move(title), width, height)) {}

    App::~App() {
        finish_frame();
        m_window.stop_recording();
    }

    void App::finish_frame() {
        if (!m_in_frame) {
            return;
        }
        if (m_show_capture_ui) {
            if (ui::begin_overlay_top_right("##viz_capture_bar")) {
                draw_capture_controls();
            }
            ui::end();
        }
        m_renderer.flush();
        m_window.end_frame();
        m_in_frame = false;
    }

    bool App::step() {
        finish_frame();

        if (!m_window.poll_events()) {
            m_window.stop_recording();
            return false;
        }

        m_window.begin_frame(m_bg_color);
        while (!m_window.frame_active()) {
            std::this_thread::sleep_for(std::chrono::milliseconds(16));
            if (!m_window.poll_events()) {
                m_window.stop_recording();
                return false;
            }
            m_window.begin_frame(m_bg_color);
        }

        m_elapsed += m_window.dt();
        if (m_capture_toast_timer > 0.0f) {
            m_capture_toast_timer -= m_window.dt();
        }
        if (std::string note = m_window.poll_capture_status(); !note.empty()) {
            m_last_capture_msg = std::move(note);
            m_capture_toast_timer = 2.5f;
        }

        if (!ui::want_capture_keyboard()) {
            if (m_screenshot_key != Key::Count && m_window.key_pressed(m_screenshot_key)) {
                save_screenshot("", m_capture_include_ui);
            }
            if (m_record_key != Key::Count && m_window.key_pressed(m_record_key)) {
                if (m_window.is_recording()) {
                    stop_recording();
                } else {
                    VideoDesc vd;
                    vd.include_ui = m_capture_include_ui;
                    start_recording("", vd);
                }
            }
        }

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

    void App::draw_capture_controls() {
        if (ui::button("Shot (F12)")) {
            save_screenshot("", m_capture_include_ui);
        }
        ui::same_line();

        const bool rec = m_window.is_recording();
        char rec_label[64];
        if (rec) {
            const int secs = static_cast<int>(m_window.recording_elapsed());
            std::snprintf(rec_label, sizeof(rec_label), "Stop (F9) %02d:%02d", secs / 60, secs % 60);
        } else {
            std::snprintf(rec_label, sizeof(rec_label), "Rec (F9)");
        }

        if (ui::toggle_button(rec_label, rec)) {
            if (rec) {
                stop_recording();
            } else {
                VideoDesc vd;
                vd.include_ui = m_capture_include_ui;
                start_recording("", vd);
            }
        }

        const int pending = m_window.active_saves();
        if (pending > 0) {
            static constexpr const char *kDots[] = {"", ".", "..", "..."};
            const auto phase = static_cast<std::size_t>(static_cast<int>(m_elapsed * 4.0f) & 3);
            ui::same_line();
            ui::text_colored(Color::yellow(), "Saving (%d)%s", pending, kDots[phase]);
        } else if (m_capture_toast_timer > 0.0f && !m_last_capture_msg.empty()) {
            ui::same_line();
            ui::text_colored(Color::green(), "%s", m_last_capture_msg.c_str());
        }
    }

    std::string App::save_screenshot(const std::string &path) { return save_screenshot(path, m_capture_include_ui); }

    std::string App::save_screenshot(const std::string &path, bool include_ui) {
        std::string saved = m_window.save_screenshot(path, include_ui);
        if (!saved.empty()) {
            m_last_capture_msg = "Saving " + saved;
            m_capture_toast_timer = 2.0f;
        }
        return saved;
    }

    bool App::start_recording(const std::string &path, const VideoDesc &desc) {
        const bool ok = m_window.start_recording(path, desc);
        if (!ok) {
            m_last_capture_msg = "ffmpeg failed";
            m_capture_toast_timer = 3.0f;
        }
        return ok;
    }

    void App::stop_recording() {
        if (m_window.is_recording()) {
            const std::string out = m_window.recording_path();
            m_window.stop_recording();
            m_last_capture_msg = "Finalizing " + out;
            m_capture_toast_timer = 3.0f;
        }
    }

    bool App::is_recording() const { return m_window.is_recording(); }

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
