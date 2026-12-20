#include "demo.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <random>
#include <vector>

class GradientDemo final : public Demo {
public:
    const char* name() const override {
        return "Gradient Descent";
    }
    const char* description() const override {
        return "3D surface optimization + 2D heatmap & gradient field";
    }

    void init(viz::App& /*app*/) override {
        m_heatmap.clear();
        m_heatmap.reserve(static_cast<std::size_t>(kHmN * kHmN));
        for (int ir = 0; ir < kHmN; ++ir) {
            const float pz_cell = -kB + (static_cast<float>(ir) + 0.5f) * (2.0f * kB / static_cast<float>(kHmN));
            for (int ic = 0; ic < kHmN; ++ic) {
                const float px_cell = -kB + (static_cast<float>(ic) + 0.5f) * (2.0f * kB / static_cast<float>(kHmN));
                m_heatmap.push_back(loss(px_cell, pz_cell));
            }
        }
        m_px = 3.1f;
        m_pz = 2.6f;
        m_vx = 0.0f;
        m_vz = 0.0f;
        m_trail = {{m_px, m_pz}};
    }

    void step(viz::App& app, bool show_ui) override {
        if (!viz::ui::want_capture_keyboard()) {
            if (app.window().key_pressed(viz::Key::Space)) {
                m_paused = !m_paused;
            }
            if (app.window().key_pressed(viz::Key::M)) {
                m_mode_2d = !m_mode_2d;
            }
            if (app.window().key_pressed(viz::Key::D)) {
                drop_random();
            }
            if (app.window().key_pressed(viz::Key::R)) {
                app.reset_camera();
            }
        }

        if (!m_paused) {
            const viz::Vec2 g = grad(m_px, m_pz);
            const float dt = app.dt();
            m_vx = m_momentum * m_vx - m_lr * g.x * dt * 10.0f;
            m_vz = m_momentum * m_vz - m_lr * g.y * dt * 10.0f;
            m_px = std::clamp(m_px + m_vx * dt * 4.0f, -kB, kB);
            m_pz = std::clamp(m_pz + m_vz * dt * 4.0f, -kB, kB);

            const viz::Vec2 last = m_trail.back();
            const float d2 = (m_px - last.x) * (m_px - last.x) + (m_pz - last.y) * (m_pz - last.y);
            if (d2 > 0.004f) {
                m_trail.push_back({m_px, m_pz});
                if (m_trail.size() > 300) {
                    m_trail.erase(m_trail.begin());
                }
            }
        }

        const float cur_y = loss(m_px, m_pz);
        const viz::Vec2 cur_g = grad(m_px, m_pz);
        char lbl[64];
        std::snprintf(lbl, sizeof(lbl), "loss = %.3f", static_cast<double>(cur_y));

        app.set_2d(m_mode_2d);

        if (m_mode_2d) {
            app.draw.heatmap_2d(m_heatmap, kHmN, kHmN, {-kB, -kB}, {kB, kB});
            app.draw.vector_field_2d(
                [&](float fx, float fz) -> viz::Vec2 {
                    const viz::Vec2 g = grad(fx, fz);
                    return {-g.x, -g.y};
                },
                {-kB, -kB}, {kB, kB}, 13, 13, 0.28f, viz::Color::white().with_alpha(0.55f));
            app.draw.polyline_2d(m_trail, viz::Color::white(), 0.05f);
            app.draw.arrow_2d({m_px, m_pz}, {m_px - cur_g.x * 0.6f, m_pz - cur_g.y * 0.6f}, viz::Color::green(), 0.04f, 0.22f);
            app.draw.point_2d({m_px, m_pz}, viz::Color::orange(), 0.16f);
            app.draw.label_2d({m_px + 0.22f, m_pz + 0.22f}, lbl, viz::Color::white());
        } else {
            app.draw.axes_3d(2.0f);
            app.draw.surface_3d([](float x, float z) { return loss(x, z); }, -kB, kB, -kB, kB, 48, 48, m_wireframe);

            std::vector<viz::Vec3> trail3d;
            trail3d.reserve(m_trail.size());
            for (const viz::Vec2& p : m_trail) {
                trail3d.push_back({p.x, loss(p.x, p.y) + 0.06f, p.y});
            }
            app.draw.polyline_3d(trail3d, viz::Color::white());

            const viz::Vec3 ball{m_px, cur_y + 0.22f, m_pz};
            app.draw.sphere_3d(ball, 0.22f, viz::Color::orange(), true);
            app.draw.arrow_3d(ball, {ball.x - cur_g.x * 0.6f, ball.y, ball.z - cur_g.y * 0.6f}, viz::Color::green(), 0.22f);
            app.draw.label_3d({ball.x, ball.y + 0.45f, ball.z}, lbl, viz::Color::white());
        }

        if (show_ui) {
            viz::ui::set_next_window_pos({12.0f, 76.0f}, true);
            if (viz::ui::begin("Gradient Descent")) {
                viz::ui::text("Keys: [D] Drop  [Space] Pause  [M] 2D/3D  [R] Reset");
                viz::ui::separator();
                viz::ui::checkbox("2D Heatmap (M)", &m_mode_2d);
                viz::ui::checkbox("Paused (Space)", &m_paused);
                if (!m_mode_2d) {
                    viz::ui::checkbox("Wireframe", &m_wireframe);
                }
                viz::ui::slider_float("Learning Rate", &m_lr, 0.01f, 0.50f);
                viz::ui::slider_float("Momentum", &m_momentum, 0.0f, 0.98f);
                if (viz::ui::button("Drop Random (D)")) {
                    drop_random();
                }
                if (viz::ui::button("Reset Camera (R)")) {
                    app.reset_camera();
                }
            }
            viz::ui::end();
        }
    }

private:
    static constexpr float kB = 4.0f;
    static constexpr int kHmN = 48;

    static float loss(float x, float z) {
        return std::sin(x * 1.3f) * std::cos(z * 1.3f) + 0.09f * (x * x + z * z);
    }

    static viz::Vec2 grad(float x, float z) {
        constexpr float h = 0.005f;
        return {(loss(x + h, z) - loss(x - h, z)) / (2.0f * h), (loss(x, z + h) - loss(x, z - h)) / (2.0f * h)};
    }

    void drop_random() {
        m_px = m_dist(m_rng);
        m_pz = m_dist(m_rng);
        m_vx = 0.0f;
        m_vz = 0.0f;
        m_trail = {{m_px, m_pz}};
    }

    std::mt19937 m_rng{42};
    std::uniform_real_distribution<float> m_dist{-3.5f, 3.5f};
    std::vector<float> m_heatmap;
    std::vector<viz::Vec2> m_trail;

    bool m_mode_2d = false;
    bool m_paused = false;
    bool m_wireframe = false;
    float m_lr = 0.15f;
    float m_momentum = 0.80f;
    float m_px = 3.1f;
    float m_pz = 2.6f;
    float m_vx = 0.0f;
    float m_vz = 0.0f;
};

REGISTER_DEMO(GradientDemo, "Gradient Descent", "3D surface optimization + 2D heatmap & gradient field");
