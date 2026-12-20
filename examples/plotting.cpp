#include "demo.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

class PlottingDemo final : public Demo {
public:
    const char* name() const override {
        return "Textures, Colormaps & Plots";
    }
    const char* description() const override {
        return "imshow_2d, viz::Texture, colormaps, plot_axes_2d, colorbar_2d, legend";
    }

    void init(viz::App& app) override {
        m_field.assign(static_cast<std::size_t>(kGridN * kGridN), 0.0f);
        m_tex_pixels.assign(static_cast<std::size_t>(kTexSize * kTexSize * 4), 255u);
        update_badge_pixels(0.0f);
        m_badge_tex = viz::Texture(app.window(), kTexSize, kTexSize, m_tex_pixels.data(), viz::TextureFilter::Linear);

        m_mode_2d = true;
        reset_cam(app);
    }

    void step(viz::App& app, bool show_ui) override {
        if (!viz::ui::want_capture_keyboard()) {
            if (app.window().key_pressed(viz::Key::Space)) {
                m_animate = !m_animate;
            }
            if (app.window().key_pressed(viz::Key::M)) {
                m_mode_2d = !m_mode_2d;
            }
            if (app.window().key_pressed(viz::Key::R)) {
                reset_cam(app);
            }
            if (app.window().key_pressed(viz::Key::C)) {
                m_cmap_idx = (m_cmap_idx + 1) % 6;
            }
        }

        if (m_animate) {
            m_t += app.dt();
        }

        const viz::Colormap cmap = cmap_at(m_cmap_idx);
        const viz::TextureFilter filt = m_linear_filter ? viz::TextureFilter::Linear : viz::TextureFilter::Nearest;

        app.set_2d(m_mode_2d);

        if (m_mode_2d) {
            constexpr float kX0 = -4.0f;
            constexpr float kX1 = 4.0f;
            constexpr float kY0 = -3.0f;
            constexpr float kY1 = 3.0f;

            // Populate 2D scalar field
            for (int r = 0; r < kGridN; ++r) {
                const float y = kY0 + (static_cast<float>(r) + 0.5f) * (kY1 - kY0) / static_cast<float>(kGridN);
                for (int c = 0; c < kGridN; ++c) {
                    const float x = kX0 + (static_cast<float>(c) + 0.5f) * (kX1 - kX0) / static_cast<float>(kGridN);
                    const float r1 = std::sqrt((x + 1.4f) * (x + 1.4f) + y * y);
                    const float r2 = std::sqrt((x - 1.4f) * (x - 1.4f) + y * y);
                    const float val = 0.5f * std::sin(r1 * 2.5f - m_t * 2.2f) + 0.5f * std::cos(r2 * 2.5f - m_t * 1.7f);
                    m_field[static_cast<std::size_t>(r * kGridN + c)] = val;
                }
            }

            // 1. GPU-textured scalar imshow
            app.draw.imshow_2d(m_field, kGridN, kGridN, {kX0, kY0}, {kX1, kY1}, cmap, -1.0f, 1.0f, filt);

            // 2. Overlay curves inside plot bounds
            app.draw.plot_2d([&](float x) { return 1.6f * std::sin(x * 1.1f + m_t * 1.4f) * std::exp(-0.04f * x * x); }, kX0, kX1, 180, viz::Color::white(), 0.045f);
            app.draw.plot_2d([&](float x) { return 0.9f * std::cos(x * 0.8f - m_t); }, kX0, kX1, 180, viz::Color::orange(), 0.04f);

            // 3. Plot chrome (ticks, numeric tick labels, grid, title)
            viz::PlotAxesDesc axes_desc;
            axes_desc.title = std::string("2D Wave Field (") + cmap_name(m_cmap_idx) + ")";
            axes_desc.x_label = "X (m)";
            axes_desc.y_label = "Y (m)";
            axes_desc.show_grid = m_show_grid;
            app.draw.plot_axes_2d({kX0, kY0}, {kX1, kY1}, axes_desc);

            // 4. Matching colorbar
            app.draw.colorbar_2d({4.45f, kY0}, {4.85f, kY1}, cmap, -1.0f, 1.0f, "Amp", 5);

            // 5. Persistent viz::Texture with live update() + rotation
            update_badge_pixels(m_t);
            m_badge_tex.update(m_tex_pixels.data());
            app.draw.image_2d(m_badge_tex, {5.55f, 2.25f}, {1.1f, 1.1f}, m_t * 0.75f);
            app.draw.label_2d({5.02f, 1.45f}, "viz::Texture", viz::Color::gray(0.85f));

            if (show_ui) {
                viz::ui::legend("##plot_legend", {12.0f, 360.0f},
                                {
                                    {"Wave envelope", viz::Color::white()},
                                    {"Carrier cos(x)", viz::Color::orange()},
                                });
            }
        } else {
            // 3D mode: Colormap surface + translucent alpha spheres (verifies Step 2 + Step 3B)
            app.draw.grid_3d(5.0f, 1.0f);
            app.draw.axes_3d(2.0f);
            app.draw.surface_3d(
                [&](float x, float z) {
                    const float r = std::sqrt(x * x + z * z);
                    return std::sin(r * 2.0f - m_t * 2.0f) * std::exp(-r * 0.16f);
                },
                -4.0f, 4.0f, -4.0f, 4.0f, 56, 56, false, cmap);

            app.draw.box_3d({0.0f, 1.3f, 0.0f}, {0.7f, 0.7f, 0.7f}, viz::Color::white(), true);
            app.draw.sphere_3d({std::cos(m_t) * 1.4f, 1.4f, std::sin(m_t) * 1.4f}, 0.65f, viz::Color::cyan().with_alpha(0.45f), true);
            app.draw.sphere_3d({-std::cos(m_t) * 1.4f, 1.4f, -std::sin(m_t) * 1.4f}, 0.65f, viz::Color::orange().with_alpha(0.45f), true);
        }

        if (show_ui) {
            viz::ui::set_next_window_pos({12.0f, 76.0f}, true);
            if (viz::ui::begin("Plotting & Textures")) {
                viz::ui::text("Keys: [Space] Pause  [M] 2D/3D  [C] Colormap  [R] Reset");
                viz::ui::separator();
                viz::ui::checkbox("2D Plot Mode (M)", &m_mode_2d);
                viz::ui::checkbox("Animate (Space)", &m_animate);
                if (m_mode_2d) {
                    viz::ui::checkbox("Linear Texture Filter", &m_linear_filter);
                    viz::ui::checkbox("Show Grid", &m_show_grid);
                }
                viz::ui::text("Colormap: %s", cmap_name(m_cmap_idx));
                if (viz::ui::button("Next Colormap (C)")) {
                    m_cmap_idx = (m_cmap_idx + 1) % 6;
                }
                viz::ui::same_line();
                if (viz::ui::button("Reset Camera (R)")) {
                    reset_cam(app);
                }
            }
            viz::ui::end();
        }
    }

private:
    static constexpr int kGridN = 64;
    static constexpr int kTexSize = 32;

    std::vector<float> m_field;
    std::vector<std::uint8_t> m_tex_pixels;
    viz::Texture m_badge_tex;

    bool m_mode_2d = true;
    bool m_animate = true;
    bool m_linear_filter = true;
    bool m_show_grid = true;
    int m_cmap_idx = 1; // Viridis
    float m_t = 0.0f;

    static viz::Colormap cmap_at(int idx) {
        static constexpr viz::Colormap kMaps[6] = {
            viz::Colormap::Classic, viz::Colormap::Viridis, viz::Colormap::Plasma, viz::Colormap::Magma, viz::Colormap::Turbo, viz::Colormap::Grayscale,
        };
        return kMaps[static_cast<std::size_t>(idx % 6)];
    }

    static const char* cmap_name(int idx) {
        static constexpr const char* kNames[6] = {
            "Classic", "Viridis", "Plasma", "Magma", "Turbo", "Grayscale",
        };
        return kNames[static_cast<std::size_t>(idx % 6)];
    }

    void update_badge_pixels(float t) {
        for (int y = 0; y < kTexSize; ++y) {
            const float fy = (static_cast<float>(y) + 0.5f) / static_cast<float>(kTexSize) * 2.0f - 1.0f;
            for (int x = 0; x < kTexSize; ++x) {
                const float fx = (static_cast<float>(x) + 0.5f) / static_cast<float>(kTexSize) * 2.0f - 1.0f;
                const float r = std::sqrt(fx * fx + fy * fy);
                const float a = std::atan2(fy, fx);
                const float v = 0.5f + 0.5f * std::sin(r * 6.0f - t * 3.0f + a * 2.0f);
                const viz::Color c = viz::colormap_sample(cmap_at(m_cmap_idx), v);
                const std::size_t idx = (static_cast<std::size_t>(y) * static_cast<std::size_t>(kTexSize) + static_cast<std::size_t>(x)) * 4u;
                m_tex_pixels[idx + 0] = static_cast<std::uint8_t>(std::clamp(c.r, 0.0f, 1.0f) * 255.0f);
                m_tex_pixels[idx + 1] = static_cast<std::uint8_t>(std::clamp(c.g, 0.0f, 1.0f) * 255.0f);
                m_tex_pixels[idx + 2] = static_cast<std::uint8_t>(std::clamp(c.b, 0.0f, 1.0f) * 255.0f);
                m_tex_pixels[idx + 3] = (r <= 1.0f) ? 255u : 0u;
            }
        }
    }

    void reset_cam(viz::App& app) {
        app.reset_camera();
        app.camera_2d().center = {0.7f, 0.0f};
        app.camera_2d().view_height = 8.4f;
        app.camera_3d().target = {0.0f, 0.5f, 0.0f};
        app.camera_3d().distance = 11.5f;
    }
};

REGISTER_DEMO(PlottingDemo, "Textures, Colormaps & Plots", "imshow_2d, viz::Texture, colormaps, plot_axes_2d, colorbar_2d, legend");
