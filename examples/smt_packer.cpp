#include "demo.hpp"

#include <viz/smt.hpp>

#include <array>
#include <cmath>
#include <cstdio>
#include <vector>

class SmtPackerDemo final : public Demo {
public:
    const char* name() const override { return "SMT Box Packer"; }
    const char* description() const override { return "Z3 constraint layout + 2D/3D obstacle picking"; }

    void init(viz::App& app) override {
        reset_cam(app);
        m_obstacles.fill(false);
        m_obstacles[static_cast<std::size_t>(3 * kN + 3)] = true;
        m_obstacles[static_cast<std::size_t>(3 * kN + 4)] = true;
        m_sol_x.assign(m_specs.size(), 0);
        m_sol_y.assign(m_specs.size(), 0);
        solve_layout();
    }

    void step(viz::App& app, bool show_ui) override {
        if (!viz::ui::want_capture_keyboard()) {
            if (app.window().key_pressed(viz::Key::M)) { m_mode_2d = !m_mode_2d; }
            if (app.window().key_pressed(viz::Key::C)) {
                m_obstacles.fill(false);
                solve_layout();
            }
            if (app.window().key_pressed(viz::Key::R)) {
                reset_cam(app);
            }
        }

        const bool can_paint = m_paint_mode || app.window().key_down(viz::Key::LeftShift);
        app.set_auto_camera(!can_paint);
        app.set_2d(m_mode_2d);

        int  hover_x   = -1;
        int  hover_y   = -1;
        bool has_hover = false;

        if (!viz::ui::want_capture_mouse()) {
            if (m_mode_2d) {
                const viz::Vec2 w = app.mouse_world_2d();
                hover_x           = static_cast<int>(std::floor(w.x));
                hover_y           = static_cast<int>(std::floor(w.y));
                has_hover         = (hover_x >= 0 && hover_x < kN && hover_y >= 0 && hover_y < kN);
            } else {
                const viz::Ray3 ray    = app.mouse_ray_3d();
                float           best_t = 1e30f;

                for (int oy = 0; oy < kN; ++oy) {
                    for (int ox = 0; ox < kN; ++ox) {
                        if (!m_obstacles[static_cast<std::size_t>(oy * kN + ox)]) {
                            continue;
                        }
                        float           t_hit = 0.0f;
                        const viz::Vec3 bmin{static_cast<float>(ox) + 0.06f, 0.0f, static_cast<float>(oy) + 0.06f};
                        const viz::Vec3 bmax{static_cast<float>(ox) + 0.94f, 0.5f, static_cast<float>(oy) + 0.94f};
                        if (ray.intersect_box(bmin, bmax, t_hit) && t_hit < best_t) {
                            best_t    = t_hit;
                            hover_x   = ox;
                            hover_y   = oy;
                            has_hover = true;
                        }
                    }
                }

                viz::Vec3 ground_hit{};
                if (ray.intersect_y_plane(0.0f, ground_hit)) {
                    const float dx       = ground_hit.x - ray.origin.x;
                    const float dy       = ground_hit.y - ray.origin.y;
                    const float dz       = ground_hit.z - ray.origin.z;
                    const float t_ground = std::sqrt(dx * dx + dy * dy + dz * dz);
                    const int   gx       = static_cast<int>(std::floor(ground_hit.x));
                    const int   gy       = static_cast<int>(std::floor(ground_hit.z));
                    if (t_ground < best_t && gx >= 0 && gx < kN && gy >= 0 && gy < kN) {
                        hover_x   = gx;
                        hover_y   = gy;
                        has_hover = true;
                    }
                }
            }

            if (has_hover && can_paint && app.window().mouse_pressed(viz::MouseButton::Left)) {
                const auto idx   = static_cast<std::size_t>(hover_y * kN + hover_x);
                m_obstacles[idx] = !m_obstacles[idx];
                solve_layout();
            }
        }

        const viz::Color border_col = m_is_sat ? viz::Color::gray(0.65f) : viz::Color::red();

        if (m_mode_2d) {
            for (int i = 0; i <= kN; ++i) {
                const float f = static_cast<float>(i);
                app.draw.line_2d({f, 0.0f}, {f, static_cast<float>(kN)}, viz::Color::gray(0.28f));
                app.draw.line_2d({0.0f, f}, {static_cast<float>(kN), f}, viz::Color::gray(0.28f));
            }
            app.draw.rect_2d({0.0f, 0.0f}, {static_cast<float>(kN), static_cast<float>(kN)}, border_col, false);

            for (int oy = 0; oy < kN; ++oy) {
                for (int ox = 0; ox < kN; ++ox) {
                    if (m_obstacles[static_cast<std::size_t>(oy * kN + ox)]) {
                        app.draw.rect_2d(
                            {static_cast<float>(ox) + 0.06f, static_cast<float>(oy) + 0.06f},
                            {static_cast<float>(ox + 1) - 0.06f, static_cast<float>(oy + 1) - 0.06f},
                            viz::Color::red().with_alpha(0.75f), true
                        );
                    }
                }
            }

            if (m_is_sat) {
                for (std::size_t i = 0; i < m_specs.size(); ++i) {
                    const float x0 = static_cast<float>(m_sol_x[i]);
                    const float y0 = static_cast<float>(m_sol_y[i]);
                    const float w  = static_cast<float>(m_specs[i].w);
                    const float h  = static_cast<float>(m_specs[i].h);
                    app.draw.rect_2d({x0 + 0.05f, y0 + 0.05f}, {x0 + w - 0.05f, y0 + h - 0.05f},
                                     m_specs[i].color.with_alpha(0.85f), true);
                    char lbl[32];
                    std::snprintf(lbl, sizeof(lbl), "B%zu (%dx%d)", i, m_specs[i].w, m_specs[i].h);
                    app.draw.label_2d({x0 + 0.15f, y0 + h * 0.5f}, lbl, viz::Color::white());
                }
            }

            if (has_hover) {
                app.draw.rect_2d(
                    {static_cast<float>(hover_x), static_cast<float>(hover_y)},
                    {static_cast<float>(hover_x + 1), static_cast<float>(hover_y + 1)},
                    can_paint ? viz::Color::yellow() : viz::Color::white(), false
                );
            }
        } else {
            for (int i = 0; i <= kN; ++i) {
                const float f = static_cast<float>(i);
                app.draw.line_3d({f, 0.0f, 0.0f}, {f, 0.0f, static_cast<float>(kN)}, viz::Color::gray(0.28f));
                app.draw.line_3d({0.0f, 0.0f, f}, {static_cast<float>(kN), 0.0f, f}, viz::Color::gray(0.28f));
            }
            app.draw.box_3d({static_cast<float>(kN) * 0.5f, 0.0f, static_cast<float>(kN) * 0.5f},
                            {static_cast<float>(kN), 0.02f, static_cast<float>(kN)}, border_col, false, false);

            for (int oy = 0; oy < kN; ++oy) {
                for (int ox = 0; ox < kN; ++ox) {
                    if (m_obstacles[static_cast<std::size_t>(oy * kN + ox)]) {
                        app.draw.box_3d(
                            {static_cast<float>(ox) + 0.5f, 0.25f, static_cast<float>(oy) + 0.5f},
                            {0.88f, 0.5f, 0.88f}, viz::Color::red(), true
                        );
                    }
                }
            }

            if (m_is_sat) {
                for (std::size_t i = 0; i < m_specs.size(); ++i) {
                    const float w  = static_cast<float>(m_specs[i].w);
                    const float h  = static_cast<float>(m_specs[i].h);
                    const float cx = static_cast<float>(m_sol_x[i]) + w * 0.5f;
                    const float cz = static_cast<float>(m_sol_y[i]) + h * 0.5f;
                    app.draw.box_3d({cx, 0.45f, cz}, {w - 0.1f, 0.9f, h - 0.1f}, m_specs[i].color, true);

                    char lbl[32];
                    std::snprintf(lbl, sizeof(lbl), "B%zu (%dx%d)", i, m_specs[i].w, m_specs[i].h);
                    app.draw.label_3d({cx, 1.05f, cz}, lbl, viz::Color::white());
                }
            }

            if (has_hover) {
                const bool       on_obs    = m_obstacles[static_cast<std::size_t>(hover_y * kN + hover_x)];
                const viz::Color hover_col = can_paint ? viz::Color::yellow() : viz::Color::white();
                if (on_obs) {
                    app.draw.box_3d(
                        {static_cast<float>(hover_x) + 0.5f, 0.25f, static_cast<float>(hover_y) + 0.5f},
                        {0.94f, 0.54f, 0.94f}, hover_col, false, false
                    );
                } else {
                    app.draw.box_3d(
                        {static_cast<float>(hover_x) + 0.5f, 0.04f, static_cast<float>(hover_y) + 0.5f},
                        {0.96f, 0.08f, 0.96f}, hover_col, false, false
                    );
                }
            }
        }

        if (show_ui) {
            viz::ui::set_next_window_pos({12.0f, 76.0f}, true);
            if (viz::ui::begin("SMT Packer", true)) {
                viz::ui::text("Status: %s", m_is_sat ? "SAT (solved)" : "UNSAT (no valid layout)");
                if (has_hover) {
                    viz::ui::text("Cursor Cell: (%d, %d)", hover_x, hover_y);
                } else {
                    viz::ui::text("Cursor Cell: (-, -)");
                }
                viz::ui::separator();
                viz::ui::checkbox("2D Mode (M)", &m_mode_2d);
                viz::ui::checkbox("Paint Obstacles (or hold Shift)", &m_paint_mode);
                if (viz::ui::checkbox("Balance X Center", &m_balance_x)) {
                    solve_layout();
                }
                if (viz::ui::button("Clear Obstacles (C)")) {
                    m_obstacles.fill(false);
                    solve_layout();
                }
                if (viz::ui::button("Reset Camera (R)")) {
                    reset_cam(app);
                }
            }
            viz::ui::end();
        }
    }

private:
    static constexpr int kN = 8;

    struct BlockSpec {
        int        w;
        int        h;
        viz::Color color;
    };

    const std::vector<BlockSpec> m_specs = {
        {3, 2, viz::Color::orange()},
        {2, 2, viz::Color::blue()},
        {2, 3, viz::Color::green()},
        {2, 1, viz::Color::cyan()},
        {1, 3, viz::Color::yellow()},
    };

    std::array<bool, static_cast<std::size_t>(kN * kN)> m_obstacles{};
    std::vector<int>                                    m_sol_x;
    std::vector<int>                                    m_sol_y;
    bool                                                m_is_sat     = true;
    bool                                                m_mode_2d    = false;
    bool                                                m_paint_mode = false;
    bool                                                m_balance_x  = true;

    void reset_cam(viz::App& app) {
        app.reset_camera();
        app.camera_2d().center      = {static_cast<float>(kN) * 0.5f, static_cast<float>(kN) * 0.5f};
        app.camera_2d().view_height = 10.5f;
        app.camera_3d().target      = {static_cast<float>(kN) * 0.5f, 0.0f, static_cast<float>(kN) * 0.5f};
        app.camera_3d().distance    = 14.0f;
    }

    void solve_layout() {
        viz::smt::Solver s;
        std::vector<viz::smt::Expr> xs;
        std::vector<viz::smt::Expr> ys;
        std::vector<viz::smt::Expr> x_moments;
        int                         total_area = 0;

        for (std::size_t i = 0; i < m_specs.size(); ++i) {
            const auto& b = m_specs[i];
            auto        x = s.int_var("x" + std::to_string(i));
            auto        y = s.int_var("y" + std::to_string(i));
            s.add(x >= 0 && x <= kN - b.w);
            s.add(y >= 0 && y <= kN - b.h);
            xs.push_back(x);
            ys.push_back(y);

            const int area = b.w * b.h;
            total_area += area;
            x_moments.push_back(area * (2 * x + b.w));
        }

        for (std::size_t i = 0; i < m_specs.size(); ++i) {
            for (std::size_t j = i + 1; j < m_specs.size(); ++j) {
                s.add((xs[i] + m_specs[i].w <= xs[j]) ||
                      (xs[j] + m_specs[j].w <= xs[i]) ||
                      (ys[i] + m_specs[i].h <= ys[j]) ||
                      (ys[j] + m_specs[j].h <= ys[i]));
            }
        }

        for (int oy = 0; oy < kN; ++oy) {
            for (int ox = 0; ox < kN; ++ox) {
                if (!m_obstacles[static_cast<std::size_t>(oy * kN + ox)]) {
                    continue;
                }
                for (std::size_t i = 0; i < m_specs.size(); ++i) {
                    s.add((xs[i] + m_specs[i].w <= ox) || (xs[i] > ox) ||
                          (ys[i] + m_specs[i].h <= oy) || (ys[i] > oy));
                }
            }
        }

        if (m_balance_x) {
            auto m_sum = viz::smt::sum(x_moments);
            s.add(m_sum >= total_area * kN - 3 && m_sum <= total_area * kN + 3);
        }

        m_is_sat = (s.solve() == viz::smt::Status::Sat);
        if (m_is_sat) {
            for (std::size_t i = 0; i < m_specs.size(); ++i) {
                m_sol_x[i] = static_cast<int>(s.get_int(xs[i]));
                m_sol_y[i] = static_cast<int>(s.get_int(ys[i]));
            }
        }
    }
};

REGISTER_DEMO(SmtPackerDemo, "SMT Box Packer", "Z3 constraint layout + 2D/3D obstacle picking");
