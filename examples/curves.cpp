#include "demo.hpp"

#include <cmath>
#include <vector>
#include <cstdio>

class CurvesDemo final : public Demo {
public:
    const char *name() const override { return "Curves & Splines"; }
    const char *description() const override { return "Same 3D flight path: edit waypoints in 2D, view orbit in 3D"; }

    void init(viz::App &app) override {
        // Shared waypoints in (X, Y = height, Z)
        m_waypoints = {
            {-3.5f, 0.8f, -2.5f},
            {-1.5f, 3.2f,  2.5f},
            { 2.0f, 1.4f,  3.0f},
            { 3.5f, 3.8f, -0.5f},
            { 1.0f, 0.6f, -3.2f},
        };
        m_t = 0.0f;
        m_drag_idx = -1;
        reset_cam(app);
    }

    void step(viz::App &app, bool show_ui) override {
        if (!viz::ui::want_capture_keyboard()) {
            if (app.window().key_pressed(viz::Key::M)) {
                m_mode_2d = !m_mode_2d;
            }
            if (app.window().key_pressed(viz::Key::Space)) {
                m_animate = !m_animate;
            }
            if (app.window().key_pressed(viz::Key::R)) {
                reset_cam(app);
            }
        }

        if (m_animate) {
            m_t += app.dt() * m_speed;
        }

        app.set_2d(m_mode_2d);

        // 2D Mouse dragging: edit shared waypoint (x, z) on the top-down plane
        if (m_mode_2d && !viz::ui::want_capture_mouse()) {
            const viz::Vec2 m = app.mouse_world_2d();
            if (app.window().mouse_pressed(viz::MouseButton::Left)) {
                m_drag_idx = -1;
                for (std::size_t i = 0; i < m_waypoints.size(); ++i) {
                    const float dx = m_waypoints[i].x - m.x;
                    const float dz = m_waypoints[i].z - m.y; // screen Y is world Z
                    if (dx * dx + dz * dz < 0.35f) {
                        m_drag_idx = static_cast<int>(i);
                        break;
                    }
                }
            }

            if (m_drag_idx >= 0) {
                app.set_auto_camera(false);
                if (app.window().mouse_down(viz::MouseButton::Left)) {
                    m_waypoints[static_cast<std::size_t>(m_drag_idx)].x = m.x;
                    m_waypoints[static_cast<std::size_t>(m_drag_idx)].z = m.y;
                } else {
                    m_drag_idx = -1;
                    app.set_auto_camera(true);
                }
            } else {
                app.set_auto_camera(true);
            }
        } else {
            app.set_auto_camera(true);
        }

        // Shared animated cart position along the closed Catmull-Rom loop
        const float total_spans = static_cast<float>(m_waypoints.size());
        const float span_pos    = std::fmod(m_t * 0.8f, total_spans);
        const int   s           = static_cast<int>(std::floor(span_pos));
        const float frac        = span_pos - static_cast<float>(s);

        auto at_wp = [&](int idx) -> viz::Vec3 {
            const int m = static_cast<int>(m_waypoints.size());
            return m_waypoints[static_cast<std::size_t>((idx % m + m) % m)];
        };

        auto eval_spline = [](viz::Vec3 p0, viz::Vec3 p1, viz::Vec3 p2, viz::Vec3 p3, float u) -> viz::Vec3 {
            const float u2 = u * u;
            const float u3 = u2 * u;
            return {
                0.5f * ((2.0f * p1.x) + (-p0.x + p2.x) * u + (2.0f * p0.x - 5.0f * p1.x + 4.0f * p2.x - p3.x) * u2 +
                        (-p0.x + 3.0f * p1.x - 3.0f * p2.x + p3.x) * u3),
                0.5f * ((2.0f * p1.y) + (-p0.y + p2.y) * u + (2.0f * p0.y - 5.0f * p1.y + 4.0f * p2.y - p3.y) * u2 +
                        (-p0.y + 3.0f * p1.y - 3.0f * p2.y + p3.y) * u3),
                0.5f * ((2.0f * p1.z) + (-p0.z + p2.z) * u + (2.0f * p0.z - 5.0f * p1.z + 4.0f * p2.z - p3.z) * u2 +
                        (-p0.z + 3.0f * p1.z - 3.0f * p2.z + p3.z) * u3),
            };
        };

        const viz::Vec3 cart3d = eval_spline(at_wp(s - 1), at_wp(s), at_wp(s + 1), at_wp(s + 2), frac);

        if (m_mode_2d) {
            // Top-down radar view of the ground plane (X vs Z)
            app.draw.grid_2d(8.0f, 1.0f);
            app.draw.axes_2d(3.0f);

            // 2D Projection of the 3D spline
            std::vector<viz::Vec2> spline_2d;
            spline_2d.reserve(m_waypoints.size());
            for (const auto &wp : m_waypoints) {
                spline_2d.push_back({wp.x, wp.z});
            }
            app.draw.polyline_2d(spline_2d, viz::Color::gray(0.35f), 0.02f, true);
            app.draw.catmull_rom_2d(spline_2d, viz::Color::cyan(), 0.04f, 32, true);

            // Draggable Waypoints
            for (std::size_t i = 0; i < m_waypoints.size(); ++i) {
                const bool active = (m_drag_idx == static_cast<int>(i));
                const viz::Vec2 p{m_waypoints[i].x, m_waypoints[i].z};
                app.draw.point_2d(p, active ? viz::Color::yellow() : viz::Color::orange(), 0.18f);
                char lbl[32];
                std::snprintf(lbl, sizeof(lbl), "W%zu (y=%.1f)", i, static_cast<double>(m_waypoints[i].y));
                app.draw.label_2d({p.x + 0.2f, p.y + 0.2f}, lbl, viz::Color::white());
            }

            // Animated cart (projected to top-down)
            app.draw.point_2d({cart3d.x, cart3d.z}, viz::Color::white(), 0.24f);
        } else {
            // Full 3D perspective world
            app.draw.grid_3d(8.0f, 1.0f);
            app.draw.axes_3d(2.5f);

            // Vertical support pylons from ground (y=0) to each waypoint
            for (std::size_t i = 0; i < m_waypoints.size(); ++i) {
                const auto &wp = m_waypoints[i];
                app.draw.cylinder_3d({wp.x, 0.0f, wp.z}, wp, 0.04f, viz::Color::gray(0.45f));
                app.draw.sphere_3d(wp, 0.18f, viz::Color::orange(), true);
                char lbl[16];
                std::snprintf(lbl, sizeof(lbl), "W%zu", i);
                app.draw.label_3d({wp.x, wp.y + 0.35f, wp.z}, lbl, viz::Color::white());
            }

            // Ground shadow of the spline
            std::vector<viz::Vec3> shadow_pts;
            shadow_pts.reserve(m_waypoints.size());
            for (const auto &wp : m_waypoints) {
                shadow_pts.push_back({wp.x, 0.02f, wp.z});
            }
            app.draw.catmull_rom_3d(shadow_pts, viz::Color::gray(0.25f), 24, true);

            // Elevated 3D flight trajectory
            app.draw.catmull_rom_3d(m_waypoints, viz::Color::cyan(), 32, true);

            // Animated follower cart in 3D
            app.draw.box_3d(cart3d, {0.4f, 0.25f, 0.4f}, viz::Color::white(), true);
            app.draw.point_3d(cart3d, viz::Color::yellow(), 0.1f);
        }

        if (show_ui) {
            viz::ui::set_next_window_pos({12.0f, 76.0f}, true);
            if (viz::ui::begin("Curves & Splines", true)) {
                viz::ui::text("Keys: [Space] Animate  [M] 2D/3D View  [R] Reset Cam");
                viz::ui::separator();
                viz::ui::checkbox("2D Top-Down Mode (M)", &m_mode_2d);
                viz::ui::checkbox("Animate Follower (Space)", &m_animate);
                if (m_mode_2d) {
                    viz::ui::text("Drag any W0..W4 waypoint in 2D with Left Mouse!");
                }
                viz::ui::slider_float("Speed", &m_speed, 0.0f, 3.0f);
                if (viz::ui::button("Reset Camera (R)")) {
                    reset_cam(app);
                }
            }
            viz::ui::end();
        }
    }

private:
    std::vector<viz::Vec3> m_waypoints;
    int                    m_drag_idx = -1;
    bool                   m_mode_2d  = false;
    bool                   m_animate  = true;
    float                  m_speed    = 1.0f;
    float                  m_t        = 0.0f;

    void reset_cam(viz::App &app) {
        app.reset_camera();
        app.camera_2d().center      = {0.0f, 0.0f};
        app.camera_2d().view_height = 9.0f;
        app.camera_3d().target      = {0.0f, 1.5f, 0.0f};
        app.camera_3d().distance    = 12.0f;
    }
};

REGISTER_DEMO(CurvesDemo, "Curves & Splines", "Same 3D flight path: edit waypoints in 2D, view orbit in 3D");
