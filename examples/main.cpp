#include <viz/viz.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <random>
#include <vector>

int main() {
    // 1. Starting conditions
    viz::App app("Viz - Gradient Descent");

    constexpr float B = 4.0f; // domain [-B, B] x [-B, B]
    auto loss = [](float x, float z) { return std::sin(x * 1.3f) * std::cos(z * 1.3f) + 0.09f * (x * x + z * z); };
    auto grad = [&](float x, float z) -> viz::Vec2 {
        constexpr float h = 0.005f;
        return {(loss(x + h, z) - loss(x - h, z)) / (2.0f * h), (loss(x, z + h) - loss(x, z - h)) / (2.0f * h)};
    };

    // Precompute static 2D heatmap grid once
    constexpr int hm_n = 48;
    std::vector<float> heatmap;
    heatmap.reserve(static_cast<std::size_t>(hm_n * hm_n));
    for (int ir = 0; ir < hm_n; ++ir) {
        const float pz_cell = -B + (static_cast<float>(ir) + 0.5f) * (2.0f * B / static_cast<float>(hm_n));
        for (int ic = 0; ic < hm_n; ++ic) {
            const float px_cell = -B + (static_cast<float>(ic) + 0.5f) * (2.0f * B / static_cast<float>(hm_n));
            heatmap.push_back(loss(px_cell, pz_cell));
        }
    }

    std::mt19937 rng{42};
    std::uniform_real_distribution<float> dist{-3.5f, 3.5f};

    bool mode_2d = false;
    bool paused = false;
    bool wireframe = false;
    float lr = 0.15f;
    float momentum = 0.80f;
    float px = 3.1f;
    float pz = 2.6f;
    float vx = 0.0f;
    float vz = 0.0f;
    std::vector<viz::Vec2> trail = {{px, pz}};

    auto drop_random = [&]() {
        px = dist(rng);
        pz = dist(rng);
        vx = 0.0f;
        vz = 0.0f;
        trail.assign(1, {px, pz});
    };

    // 2. Main loop
    for (; app.step();) {
        if (!viz::ui::want_capture_keyboard()) {
            if (app.window().key_pressed(viz::Key::Space)) {
                paused = !paused;
            }
            if (app.window().key_pressed(viz::Key::M)) {
                mode_2d = !mode_2d;
            }
            if (app.window().key_pressed(viz::Key::D)) {
                drop_random();
            }
            if (app.window().key_pressed(viz::Key::R)) {
                app.reset_camera();
            }
        }

        if (!paused) {
            const viz::Vec2 g = grad(px, pz);
            const float dt = app.dt();
            vx = momentum * vx - lr * g.x * dt * 10.0f;
            vz = momentum * vz - lr * g.y * dt * 10.0f;
            px = std::clamp(px + vx * dt * 4.0f, -B, B);
            pz = std::clamp(pz + vz * dt * 4.0f, -B, B);

            const viz::Vec2 last = trail.back();
            const float d2 = (px - last.x) * (px - last.x) + (pz - last.y) * (pz - last.y);
            if (d2 > 0.004f) {
                trail.push_back({px, pz});
                if (trail.size() > 300) {
                    trail.erase(trail.begin());
                }
            }
        }

        const float cur_y = loss(px, pz);
        const viz::Vec2 cur_g = grad(px, pz);
        char lbl[64];
        std::snprintf(lbl, sizeof(lbl), "loss = %.3f", static_cast<double>(cur_y));

        app.set_2d(mode_2d);

        if (mode_2d) {
            app.draw.heatmap_2d(heatmap, hm_n, hm_n, {-B, -B}, {B, B});
            app.draw.vector_field_2d(
                [&](float fx, float fz) -> viz::Vec2 {
                    const viz::Vec2 g = grad(fx, fz);
                    return {-g.x, -g.y};
                },
                {-B, -B}, {B, B}, 13, 13, 0.28f, viz::Color::white().with_alpha(0.55f));
            app.draw.polyline_2d(trail, viz::Color::white(), 0.05f);
            app.draw.arrow_2d({px, pz}, {px - cur_g.x * 0.6f, pz - cur_g.y * 0.6f}, viz::Color::green(), 0.04f, 0.22f);
            app.draw.point_2d({px, pz}, viz::Color::orange(), 0.16f);
            app.draw.label_2d({px + 0.22f, pz + 0.22f}, lbl, viz::Color::white());
        } else {
            app.draw.axes_3d(2.0f);
            app.draw.surface_3d(loss, -B, B, -B, B, 48, 48, wireframe);

            std::vector<viz::Vec3> trail3d;
            trail3d.reserve(trail.size());
            for (const viz::Vec2 &p : trail) {
                trail3d.push_back({p.x, loss(p.x, p.y) + 0.06f, p.y});
            }
            app.draw.polyline_3d(trail3d, viz::Color::white());

            const viz::Vec3 ball{px, cur_y + 0.22f, pz};
            app.draw.sphere_3d(ball, 0.22f, viz::Color::orange(), true);
            app.draw.arrow_3d(ball, {ball.x - cur_g.x * 0.6f, ball.y, ball.z - cur_g.y * 0.6f}, viz::Color::green(), 0.22f);
            app.draw.label_3d({ball.x, ball.y + 0.45f, ball.z}, lbl, viz::Color::white());
        }

        if (viz::ui::begin("Gradient Descent")) {
            viz::ui::text("Keys: [D] Drop  [Space] Pause  [M] 2D/3D  [R] Reset");
            viz::ui::separator();
            viz::ui::checkbox("2D Heatmap (M)", &mode_2d);
            viz::ui::checkbox("Paused (Space)", &paused);
            if (!mode_2d) {
                viz::ui::checkbox("Wireframe", &wireframe);
            }
            viz::ui::slider_float("Learning Rate", &lr, 0.01f, 0.50f);
            viz::ui::slider_float("Momentum", &momentum, 0.0f, 0.98f);
            if (viz::ui::button("Drop Random (D)")) {
                drop_random();
            }
            if (viz::ui::button("Reset Camera (R)")) {
                app.reset_camera();
            }
        }
        viz::ui::end();
    }

    return 0;
}
