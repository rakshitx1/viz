#include "demo.hpp"

#include <cmath>

class WaveDemo final : public Demo {
public:
    const char* name() const override { return "3D Surface & 2D Field"; }
    const char* description() const override { return "Ripple surface, cylinder, rotating box, 2D vector field"; }

    void init(viz::App& /*app*/) override {}

    void step(viz::App& app, bool show_ui) override {
        if (!viz::ui::want_capture_keyboard()) {
            if (app.window().key_pressed(viz::Key::Space)) { m_animate = !m_animate; }
            if (app.window().key_pressed(viz::Key::M))     { m_mode_2d = !m_mode_2d; }
            if (app.window().key_pressed(viz::Key::R))     { app.reset_camera(); }
        }

        if (m_animate) {
            m_t += app.dt() * m_speed;
        }

        app.set_2d(m_mode_2d);

        if (m_mode_2d) {
            app.draw.grid_2d(8.0f, 1.0f);
            app.draw.axes_2d(3.5f);
            app.draw.vector_field_2d(
                [&](float x, float y) -> viz::Vec2 {
                    return {-y * 0.4f, x * 0.4f + std::sin(x + m_t) * 0.3f};
                },
                {-5.0f, -3.5f}, {5.0f, 3.5f}, 13, 10, 0.5f, viz::Color::cyan().with_alpha(0.8f)
            );
            app.draw.plot_2d(
                [&](float x) { return std::sin(x * m_freq + m_t) * 1.4f; },
                -5.0f, 5.0f, 140, viz::Color::yellow(), 0.05f
            );
            app.draw.box_2d({std::cos(m_t) * 2.5f, std::sin(m_t) * 2.0f},
                            {0.9f, 0.5f}, m_t * 1.5f, viz::Color::orange(), true);
            app.draw.label_2d({3.6f, 0.15f}, "+X", viz::Color::red());
            app.draw.label_2d({0.15f, 3.6f}, "+Y", viz::Color::green());
        } else {
            app.draw.axes_3d(3.0f);
            app.draw.surface_3d(
                [&](float x, float z) {
                    const float r = std::sqrt(x * x + z * z);
                    return std::sin(r * m_freq - m_t * 2.5f) * std::exp(-r * 0.15f) * 1.1f;
                },
                -4.5f, 4.5f, -4.5f, 4.5f, 48, 48, m_wireframe
            );

            const viz::Vec3 orb{std::cos(m_t) * 3.0f, 1.8f, std::sin(m_t) * 3.0f};
            app.draw.cylinder_3d({0.0f, 0.0f, 0.0f}, orb, 0.08f, viz::Color::gray(0.8f));
            app.draw.box_3d(orb, {0.7f, 0.7f, 0.7f}, {m_t, m_t * 0.7f, 0.0f}, viz::Color::orange(), true);

            app.draw.label_3d({3.2f, 0.0f, 0.0f}, "X", viz::Color::red());
            app.draw.label_3d({0.0f, 3.2f, 0.0f}, "Y", viz::Color::green());
            app.draw.label_3d({0.0f, 0.0f, 3.2f}, "Z", viz::Color::blue());
            app.draw.label_3d({orb.x, orb.y + 0.65f, orb.z}, "Rotating Box", viz::Color::white());
        }

        if (show_ui) {
            viz::ui::set_next_window_pos({12.0f, 76.0f}, true);
            if (viz::ui::begin("Wave Controls", true)) {
                viz::ui::text("Keys: [Space] Pause  [M] 2D/3D  [R] Reset");
                viz::ui::separator();
                viz::ui::checkbox("2D Mode (M)", &m_mode_2d);
                viz::ui::checkbox("Animate (Space)", &m_animate);
                if (!m_mode_2d) {
                    viz::ui::checkbox("Wireframe Surface", &m_wireframe);
                }
                viz::ui::slider_float("Speed", &m_speed, 0.0f, 4.0f);
                viz::ui::slider_float("Freq", &m_freq, 0.5f, 5.0f);
                if (viz::ui::button("Reset Camera (R)")) {
                    app.reset_camera();
                }
            }
            viz::ui::end();
        }
    }

private:
    bool  m_mode_2d   = false;
    bool  m_animate   = true;
    bool  m_wireframe = false;
    float m_speed     = 1.0f;
    float m_freq      = 1.8f;
    float m_t         = 0.0f;
};

REGISTER_DEMO(WaveDemo, "3D Surface & 2D Field", "Ripple surface, cylinder, rotating box, 2D vector field");
