#include "demo.hpp"

#include <viz/smt.hpp>

#include <cmath>
#include <vector>

class SmtNQueensDemo final : public Demo {
public:
    const char* name() const override {
        return "SMT N-Queens";
    }
    const char* description() const override {
        return "Click squares (Shift+Click) to pin queens & solve via Z3";
    }

    void init(viz::App& app) override {
        m_pinned.assign(static_cast<std::size_t>(m_n), -1);
        reset_cam(app);
        solve_board();
    }

    void step(viz::App& app, bool show_ui) override {
        if (!viz::ui::want_capture_keyboard()) {
            if (app.window().key_pressed(viz::Key::M)) {
                m_mode_2d = !m_mode_2d;
            }
            if (app.window().key_pressed(viz::Key::C)) {
                m_pinned.assign(static_cast<std::size_t>(m_n), -1);
                solve_board();
            }
            if (app.window().key_pressed(viz::Key::R)) {
                reset_cam(app);
            }
        }

        const bool can_pin = m_pin_mode || app.window().key_down(viz::Key::LeftShift);
        app.set_auto_camera(!can_pin);
        app.set_2d(m_mode_2d);

        int hover_c = -1;
        int hover_r = -1;
        bool has_hover = false;

        if (!viz::ui::want_capture_mouse()) {
            if (m_mode_2d) {
                const viz::Vec2 w = app.mouse_world_2d();
                hover_c = static_cast<int>(std::floor(w.x));
                hover_r = static_cast<int>(std::floor(w.y));
            } else {
                viz::Vec3 hit{};
                if (app.mouse_ray_3d().intersect_y_plane(0.0f, hit)) {
                    hover_c = static_cast<int>(std::floor(hit.x));
                    hover_r = static_cast<int>(std::floor(hit.z));
                }
            }
            has_hover = (hover_c >= 0 && hover_c < m_n && hover_r >= 0 && hover_r < m_n);

            if (has_hover && can_pin && app.window().mouse_pressed(viz::MouseButton::Left)) {
                const auto col = static_cast<std::size_t>(hover_c);
                m_pinned[col] = (m_pinned[col] == hover_r) ? -1 : hover_r;
                solve_board();
            }
        }

        // Chessboard tiles
        std::vector<viz::Color> tiles;
        tiles.reserve(static_cast<std::size_t>(m_n * m_n));
        for (int r = 0; r < m_n; ++r) {
            for (int c = 0; c < m_n; ++c) {
                const bool light = ((r + c) % 2) == 0;
                viz::Color col = light ? viz::Color::gray(0.32f) : viz::Color::gray(0.18f);
                if (m_pinned[static_cast<std::size_t>(c)] == r) {
                    col = viz::Color::blue().with_alpha(0.65f);
                }
                tiles.push_back(col);
            }
        }

        const float nf = static_cast<float>(m_n);
        if (m_mode_2d) {
            app.draw.cells_2d(tiles, m_n, m_n, {0.0f, 0.0f}, {nf, nf});
            app.draw.rect_2d({0.0f, 0.0f}, {nf, nf}, m_is_sat ? viz::Color::gray(0.7f) : viz::Color::red(), false);

            if (m_is_sat) {
                for (int c = 0; c < m_n; ++c) {
                    const int r = m_queen_row[static_cast<std::size_t>(c)];
                    const bool pin = (m_pinned[static_cast<std::size_t>(c)] == r);
                    const viz::Vec2 pos{static_cast<float>(c) + 0.5f, static_cast<float>(r) + 0.5f};
                    app.draw.circle_2d(pos, 0.34f, pin ? viz::Color::cyan() : viz::Color::orange(), true);
                    app.draw.label_2d({pos.x - 0.08f, pos.y + 0.1f}, "Q", viz::Color::black());
                }
            }

            if (has_hover) {
                app.draw.rect_2d({static_cast<float>(hover_c), static_cast<float>(hover_r)}, {static_cast<float>(hover_c + 1), static_cast<float>(hover_r + 1)},
                                 can_pin ? viz::Color::yellow() : viz::Color::white(), false);
            }
        } else {
            for (int r = 0; r < m_n; ++r) {
                for (int c = 0; c < m_n; ++c) {
                    const viz::Color& col = tiles[static_cast<std::size_t>(r * m_n + c)];
                    app.draw.box_3d({static_cast<float>(c) + 0.5f, -0.04f, static_cast<float>(r) + 0.5f}, {0.96f, 0.08f, 0.96f}, col, true);
                }
            }

            if (m_is_sat) {
                for (int c = 0; c < m_n; ++c) {
                    const int r = m_queen_row[static_cast<std::size_t>(c)];
                    const bool pin = (m_pinned[static_cast<std::size_t>(c)] == r);
                    const viz::Color col = pin ? viz::Color::cyan() : viz::Color::orange();
                    const float cx = static_cast<float>(c) + 0.5f;
                    const float cz = static_cast<float>(r) + 0.5f;
                    app.draw.cylinder_3d({cx, 0.0f, cz}, {cx, 0.7f, cz}, 0.24f, col, true);
                    app.draw.sphere_3d({cx, 0.85f, cz}, 0.20f, col, true);
                }
            }

            if (has_hover) {
                app.draw.box_3d({static_cast<float>(hover_c) + 0.5f, 0.04f, static_cast<float>(hover_r) + 0.5f}, {0.98f, 0.08f, 0.98f}, can_pin ? viz::Color::yellow() : viz::Color::white(), false,
                                false);
            }
        }

        if (show_ui) {
            viz::ui::set_next_window_pos({12.0f, 76.0f}, true);
            if (viz::ui::begin("SMT N-Queens")) {
                viz::ui::text("Status: %s", m_is_sat ? "SAT" : "UNSAT (conflicting pins)");
                viz::ui::separator();
                if (viz::ui::slider_int("Board N", &m_n, 4, 12)) {
                    m_pinned.assign(static_cast<std::size_t>(m_n), -1);
                    reset_cam(app);
                    solve_board();
                }
                viz::ui::checkbox("2D Mode (M)", &m_mode_2d);
                viz::ui::checkbox("Pin Mode (or hold Shift)", &m_pin_mode);
                if (viz::ui::button("Clear Pins (C)")) {
                    m_pinned.assign(static_cast<std::size_t>(m_n), -1);
                    solve_board();
                }
                if (viz::ui::button("Reset Camera (R)")) {
                    reset_cam(app);
                }
            }
            viz::ui::end();
        }
    }

private:
    int m_n = 8;
    bool m_is_sat = true;
    bool m_mode_2d = false;
    bool m_pin_mode = false;
    std::vector<int> m_pinned;
    std::vector<int> m_queen_row;

    void reset_cam(viz::App& app) {
        const float half = static_cast<float>(m_n) * 0.5f;
        app.reset_camera();
        app.camera_2d().center = {half, half};
        app.camera_2d().view_height = static_cast<float>(m_n) + 2.0f;
        app.camera_3d().target = {half, 0.0f, half};
        app.camera_3d().distance = static_cast<float>(m_n) * 1.65f;
    }

    void solve_board() {
        viz::smt::Solver s;
        std::vector<viz::smt::Expr> q;
        q.reserve(static_cast<std::size_t>(m_n));

        for (int c = 0; c < m_n; ++c) {
            auto row = s.int_var("q" + std::to_string(c));
            s.add(row >= 0 && row < m_n);
            if (m_pinned[static_cast<std::size_t>(c)] >= 0) {
                s.add(row == m_pinned[static_cast<std::size_t>(c)]);
            }
            q.push_back(row);
        }

        s.add(viz::smt::distinct(q));

        for (int i = 0; i < m_n; ++i) {
            for (int j = i + 1; j < m_n; ++j) {
                const int dc = j - i;
                s.add(q[static_cast<std::size_t>(i)] - q[static_cast<std::size_t>(j)] != dc);
                s.add(q[static_cast<std::size_t>(j)] - q[static_cast<std::size_t>(i)] != dc);
            }
        }

        m_is_sat = (s.solve() == viz::smt::Status::Sat);
        m_queen_row.assign(static_cast<std::size_t>(m_n), 0);
        if (m_is_sat) {
            for (int c = 0; c < m_n; ++c) {
                m_queen_row[static_cast<std::size_t>(c)] = static_cast<int>(s.get_int(q[static_cast<std::size_t>(c)]));
            }
        }
    }
};

REGISTER_DEMO(SmtNQueensDemo, "SMT N-Queens", "Click squares (Shift+Click) to pin queens & solve via Z3");
