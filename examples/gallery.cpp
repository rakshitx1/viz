#include <viz/smt.hpp>
#include <viz/viz.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace {

    constexpr float kTwoPi = 6.28318530717958647692f;

    constexpr int kWidth = 1280;
    constexpr int kHeight = 720;
    constexpr int kFps = 30;
    constexpr int kVideoFrames = 180; // 3.0s @ 60fps seamless loop
    constexpr bool kVsync = true;

    const std::string kOutDir = "../gallery";

    bool begin_ready_frame(viz::Window &window,
                           const viz::Color &clear_color = {0.09f, 0.10f, 0.13f,
                                                            1.0f}) {
        if (!window.poll_events() || window.key_pressed(viz::Key::Escape)) {
            return false;
        }
        window.begin_frame(clear_color);
        while (!window.frame_active()) {
            std::this_thread::sleep_for(std::chrono::milliseconds(16));
            if (!window.poll_events() || window.key_pressed(viz::Key::Escape)) {
                return false;
            }
            window.begin_frame(clear_color);
        }
        return true;
    }

    void warmup_window(viz::Window &window, int frames = 5) {
        for (int i = 0; i < frames; ++i) {
            if (!begin_ready_frame(window)) {
                return;
            }
            window.end_frame();
        }
    }

    template <typename RenderFn>
    bool capture_scene(viz::Window &window, viz::Renderer &draw, int index,
                       int total, const std::string &stem, float hero_u,
                       RenderFn &&render_at) {
        const std::string png_path = kOutDir + "/" + stem + ".png";
        const std::string mp4_path = kOutDir + "/" + stem + ".mp4";

        std::fprintf(stdout, "[%d/%d] Capturing %s (.png + .mp4)...\n", index,
                     total, stem.c_str());
        std::fflush(stdout);

        viz::VideoDesc vd;
        vd.fps = kFps;
        vd.include_ui = true;
        vd.fixed_dt = true;
        vd.crf = 14;

        if (!window.start_recording(mp4_path, vd)) {
            std::fprintf(stderr,
                         "Warning: could not start video recording for %s (is "
                         "ffmpeg installed?).\n",
                         mp4_path.c_str());
        }

        const int hero_frame =
            std::clamp(static_cast<int>(std::round(
                           hero_u * static_cast<float>(kVideoFrames - 1))),
                       0, kVideoFrames - 1);

        for (int frame = 0; frame < kVideoFrames; ++frame) {
            if (!begin_ready_frame(window)) {
                window.stop_recording();
                return false;
            }
            const float u =
                static_cast<float>(frame) / static_cast<float>(kVideoFrames);
            render_at(u);
            draw.flush();
            if (frame == hero_frame) {
                window.save_screenshot(png_path, true);
            }
            window.end_frame();
        }

        window.stop_recording();

        // Let this scene's PNG + MP4 finish encoding while holding its final
        // frame before the next scene starts at u = 0.
        const float end_u = static_cast<float>(kVideoFrames - 1) /
                            static_cast<float>(kVideoFrames);
        while (window.active_saves() > 0) {
            if (!begin_ready_frame(window)) {
                return false;
            }
            render_at(end_u);
            draw.flush();
            window.end_frame();
        }

        return true;
    }

    // -----------------------------------------------------------------------------
    // 1. Two-Source 3D Wave Interference
    // -----------------------------------------------------------------------------
    bool run_interference_scene(viz::Window &window, viz::Renderer &draw,
                                int idx, int total) {
        constexpr float kSrcX = 1.85f;
        return capture_scene(
            window, draw, idx, total, "01_two_source_interference", 0.14f,
            [&](float u) {
                viz::Camera3D cam;
                cam.target = {0.0f, 0.25f, 0.0f};
                cam.distance = 11.8f;
                cam.pitch = 0.54f;
                cam.yaw = 0.65f + u * kTwoPi;
                draw.set_camera(cam);

                const float phase = u * kTwoPi * 2.0f;
                auto wave_y = [&](float sx, float sz) -> float {
                    const float r1 =
                        std::sqrt((sx + kSrcX) * (sx + kSrcX) + sz * sz);
                    const float r2 =
                        std::sqrt((sx - kSrcX) * (sx - kSrcX) + sz * sz);
                    const float w1 =
                        std::sin(r1 * 2.8f - phase) * std::exp(-r1 * 0.15f);
                    const float w2 =
                        std::sin(r2 * 2.8f - phase) * std::exp(-r2 * 0.15f);
                    return (w1 + w2) * 0.72f;
                };

                draw.surface_3d(wave_y, -4.6f, 4.6f, -4.6f, 4.6f, 96, 96,
                                false);

                const float emitter_y = 1.55f + 0.28f * std::sin(-phase);
                const viz::Vec3 s_left{-kSrcX, emitter_y, 0.0f};
                const viz::Vec3 s_right{kSrcX, emitter_y, 0.0f};

                draw.cylinder_3d({-kSrcX, wave_y(-kSrcX, 0.0f), 0.0f}, s_left,
                                 0.04f, viz::Color::gray(0.8f), true);
                draw.cylinder_3d({kSrcX, wave_y(kSrcX, 0.0f), 0.0f}, s_right,
                                 0.04f, viz::Color::gray(0.8f), true);
                draw.sphere_3d(s_left, 0.20f, viz::Color::cyan(), true);
                draw.sphere_3d(s_right, 0.20f, viz::Color::orange(), true);

                draw.label_3d({s_left.x, s_left.y + 0.40f, s_left.z},
                              "Source A", viz::Color::cyan());
                draw.label_3d({s_right.x, s_right.y + 0.40f, s_right.z},
                              "Source B", viz::Color::orange());
            });
    }

    // -----------------------------------------------------------------------------
    // 2. Chaotic Lorenz Attractor (Twin Diverging RK4 Trajectories)
    // -----------------------------------------------------------------------------
    std::vector<viz::Vec3> integrate_lorenz(float x0, float y0, float z0,
                                            int steps, float dt) {
        constexpr float kSigma = 10.0f;
        constexpr float kRho = 28.0f;
        constexpr float kBeta = 8.0f / 3.0f;

        auto deriv = [&](float lx, float ly, float lz) -> viz::Vec3 {
            return {
                kSigma * (ly - lx),
                lx * (kRho - lz) - ly,
                lx * ly - kBeta * lz,
            };
        };

        auto to_world = [](float lx, float ly, float lz) -> viz::Vec3 {
            return {lx * 0.135f, (lz - 2.0f) * 0.135f, ly * 0.135f};
        };

        std::vector<viz::Vec3> pts;
        pts.reserve(static_cast<std::size_t>(steps + 1));

        float lx = x0;
        float ly = y0;
        float lz = z0;
        pts.push_back(to_world(lx, ly, lz));

        for (int i = 0; i < steps; ++i) {
            const viz::Vec3 k1 = deriv(lx, ly, lz);
            const viz::Vec3 k2 =
                deriv(lx + 0.5f * dt * k1.x, ly + 0.5f * dt * k1.y,
                      lz + 0.5f * dt * k1.z);
            const viz::Vec3 k3 =
                deriv(lx + 0.5f * dt * k2.x, ly + 0.5f * dt * k2.y,
                      lz + 0.5f * dt * k2.z);
            const viz::Vec3 k4 =
                deriv(lx + dt * k3.x, ly + dt * k3.y, lz + dt * k3.z);

            lx += (dt / 6.0f) * (k1.x + 2.0f * k2.x + 2.0f * k3.x + k4.x);
            ly += (dt / 6.0f) * (k1.y + 2.0f * k2.y + 2.0f * k3.y + k4.y);
            lz += (dt / 6.0f) * (k1.z + 2.0f * k2.z + 2.0f * k3.z + k4.z);
            pts.push_back(to_world(lx, ly, lz));
        }
        return pts;
    }

    bool run_lorenz_scene(viz::Window &window, viz::Renderer &draw, int idx,
                          int total) {
        constexpr int kSteps = 2600;
        const std::vector<viz::Vec3> traj_a =
            integrate_lorenz(1.00f, 1.00f, 20.0f, kSteps, 0.006f);
        const std::vector<viz::Vec3> traj_b =
            integrate_lorenz(1.05f, 1.00f, 20.0f, kSteps, 0.006f);

        return capture_scene(
            window, draw, idx, total, "02_lorenz_attractor", 0.88f,
            [&](float u) {
                viz::Camera3D cam;
                cam.target = {0.0f, 2.85f, 0.0f};
                cam.distance = 9.8f;
                cam.pitch = 0.34f;
                cam.yaw = 0.55f + u * kTwoPi;
                draw.set_camera(cam);

                draw.grid_3d(4.5f, 0.9f, viz::Color::gray(0.18f));

                const std::size_t n_vis =
                    std::clamp(static_cast<std::size_t>(
                                   80.0f + u * static_cast<float>(kSteps - 80)),
                               std::size_t{2}, traj_a.size());

                std::vector<viz::Vec3> sub_a(
                    traj_a.begin(),
                    traj_a.begin() + static_cast<std::ptrdiff_t>(n_vis));
                std::vector<viz::Vec3> sub_b(
                    traj_b.begin(),
                    traj_b.begin() + static_cast<std::ptrdiff_t>(n_vis));

                // Subtle ground shadow projection
                std::vector<viz::Vec3> shadow_a;
                shadow_a.reserve(sub_a.size());
                for (const viz::Vec3 &pt : sub_a) {
                    shadow_a.push_back({pt.x, 0.01f, pt.z});
                }
                draw.polyline_3d(shadow_a, viz::Color::gray(0.24f));

                draw.polyline_3d(sub_a, viz::Color::cyan().with_alpha(0.85f));
                draw.polyline_3d(sub_b, viz::Color::orange().with_alpha(0.85f));

                const viz::Vec3 head_a = sub_a.back();
                const viz::Vec3 head_b = sub_b.back();
                draw.sphere_3d(head_a, 0.14f, viz::Color::cyan(), true);
                draw.sphere_3d(head_b, 0.14f, viz::Color::orange(), true);

                draw.label_3d({head_a.x, head_a.y + 0.32f, head_a.z}, "Orbit A",
                              viz::Color::cyan());
                draw.label_3d({head_b.x, head_b.y + 0.32f, head_b.z},
                              "Orbit B (dx0 = 0.05)", viz::Color::orange());
            });
    }

    // -----------------------------------------------------------------------------
    // 3. Magnetic Torus Mesh + 3D Vector Field + Field Lines
    // -----------------------------------------------------------------------------
    bool run_torus_field_scene(viz::Window &window, viz::Renderer &draw,
                               int idx, int total) {
        constexpr float kMajorR = 2.15f;
        constexpr float kMinorR = 0.54f;
        constexpr int kRings = 56;
        constexpr int kSides = 28;

        std::vector<viz::Vec3> positions;
        std::vector<viz::Vec3> normals;
        std::vector<std::uint32_t> indices;

        positions.reserve(
            static_cast<std::size_t>((kRings + 1) * (kSides + 1)));
        normals.reserve(static_cast<std::size_t>((kRings + 1) * (kSides + 1)));
        indices.reserve(static_cast<std::size_t>(kRings * kSides * 6));

        for (int i = 0; i <= kRings; ++i) {
            const float theta =
                kTwoPi * static_cast<float>(i) / static_cast<float>(kRings);
            const float ct = std::cos(theta);
            const float st = std::sin(theta);

            for (int j = 0; j <= kSides; ++j) {
                const float phi =
                    kTwoPi * static_cast<float>(j) / static_cast<float>(kSides);
                const float cp = std::cos(phi);
                const float sp = std::sin(phi);

                normals.push_back({cp * ct, sp, cp * st});
                positions.push_back({(kMajorR + kMinorR * cp) * ct,
                                     kMinorR * sp,
                                     (kMajorR + kMinorR * cp) * st});
            }
        }

        const std::uint32_t stride = static_cast<std::uint32_t>(kSides + 1);
        for (int i = 0; i < kRings; ++i) {
            for (int j = 0; j < kSides; ++j) {
                const std::uint32_t i0 =
                    static_cast<std::uint32_t>(i) * stride +
                    static_cast<std::uint32_t>(j);
                const std::uint32_t i1 =
                    static_cast<std::uint32_t>(i + 1) * stride +
                    static_cast<std::uint32_t>(j);
                const std::uint32_t i2 =
                    static_cast<std::uint32_t>(i + 1) * stride +
                    static_cast<std::uint32_t>(j + 1);
                const std::uint32_t i3 =
                    static_cast<std::uint32_t>(i) * stride +
                    static_cast<std::uint32_t>(j + 1);
                indices.push_back(i0);
                indices.push_back(i1);
                indices.push_back(i2);
                indices.push_back(i0);
                indices.push_back(i2);
                indices.push_back(i3);
            }
        }

        return capture_scene(
            window, draw, idx, total, "03_magnetic_torus_field", 0.10f,
            [&](float u) {
                viz::Camera3D cam;
                cam.target = {0.0f, 0.0f, 0.0f};
                cam.distance = 10.2f;
                cam.pitch = 0.48f;
                cam.yaw = 0.65f + u * kTwoPi;
                draw.set_camera(cam);

                draw.grid_3d(4.8f, 0.96f, viz::Color::gray(0.18f));
                draw.mesh_3d(positions, normals, indices, viz::Color::orange());

                draw.vector_field_3d(
                    [&](float fx, float fy, float fz) -> viz::Vec3 {
                        const float rho = std::sqrt(fx * fx + fz * fz);
                        if (rho < 0.35f) {
                            return {0.0f, 0.75f, 0.0f};
                        }
                        const float inv_r = 1.0f / (0.65f + rho * 0.40f);
                        return {
                            (-fz / rho) * inv_r * 1.4f,
                            (kMajorR - rho) * 0.25f - fy * 0.15f,
                            (fx / rho) * inv_r * 1.4f,
                        };
                    },
                    {-3.6f, -1.6f, -3.6f}, {3.6f, 1.6f, 3.6f}, 6, 4, 6, 0.52f,
                    viz::Color::cyan().with_alpha(0.70f));

                // 6 poloidal magnetic field loops threading the torus +
                // animated tracers
                constexpr int kNumLoops = 6;
                constexpr float kLoopR = 1.25f;
                for (int k = 0; k < kNumLoops; ++k) {
                    const float theta = kTwoPi * static_cast<float>(k) /
                                        static_cast<float>(kNumLoops);
                    const float ct = std::cos(theta);
                    const float st = std::sin(theta);

                    auto loop_pt = [&](float phi) -> viz::Vec3 {
                        const float rad = kMajorR + kLoopR * std::cos(phi);
                        return {rad * ct, kLoopR * std::sin(phi), rad * st};
                    };

                    draw.curve_3d(loop_pt, 0.0f, kTwoPi, 64,
                                  viz::Color::white().with_alpha(0.75f), true);

                    const float tracer_phi =
                        u * kTwoPi +
                        static_cast<float>(k) *
                            (kTwoPi / static_cast<float>(kNumLoops));
                    const viz::Vec3 tracer = loop_pt(tracer_phi);
                    draw.sphere_3d(tracer, 0.12f, viz::Color::yellow(), true);
                }
                draw.label_3d({0.0f, 1.65f, 0.0f}, "Toroidal Flux Loops",
                              viz::Color::white());
            });
    }

    // -----------------------------------------------------------------------------
    // 4. 3D Multi-Optimizer Gradient Descent Race
    // -----------------------------------------------------------------------------
    float landscape_loss(float lx, float lz) {
        return std::sin(lx * 1.25f) * std::cos(lz * 1.25f) +
               0.09f * (lx * lx + lz * lz);
    }

    viz::Vec2 landscape_grad(float lx, float lz) {
        constexpr float h = 0.005f;
        return {
            (landscape_loss(lx + h, lz) - landscape_loss(lx - h, lz)) /
                (2.0f * h),
            (landscape_loss(lx, lz + h) - landscape_loss(lx, lz - h)) /
                (2.0f * h),
        };
    }

    struct OptimizerRun {
        float px = 0.0f;
        float pz = 0.0f;
        viz::Vec2 grad{};
        std::vector<viz::Vec3> trail;
    };

    OptimizerRun run_momentum_gd(float start_x, float start_z, int steps) {
        constexpr float kBound = 4.0f;
        constexpr float kLr = 0.22f;
        constexpr float kMomentum = 0.84f;
        constexpr float kDt = 0.022f;

        float px = start_x;
        float pz = start_z;
        float vx = 0.0f;
        float vz = 0.0f;

        std::vector<viz::Vec2> path2d = {{px, pz}};
        for (int i = 0; i < steps; ++i) {
            const viz::Vec2 g = landscape_grad(px, pz);
            vx = kMomentum * vx - kLr * g.x * kDt * 10.0f;
            vz = kMomentum * vz - kLr * g.y * kDt * 10.0f;
            px = std::clamp(px + vx * kDt * 4.0f, -kBound, kBound);
            pz = std::clamp(pz + vz * kDt * 4.0f, -kBound, kBound);

            const viz::Vec2 &prev = path2d.back();
            if ((px - prev.x) * (px - prev.x) + (pz - prev.y) * (pz - prev.y) >
                0.003f) {
                path2d.push_back({px, pz});
            }
        }
        path2d.push_back({px, pz});

        OptimizerRun out;
        out.px = px;
        out.pz = pz;
        out.grad = landscape_grad(px, pz);
        out.trail.reserve(path2d.size());
        for (const viz::Vec2 &pt : path2d) {
            out.trail.push_back(
                {pt.x, landscape_loss(pt.x, pt.y) + 0.055f, pt.y});
        }
        return out;
    }

    bool run_gradient_race_scene(viz::Window &window, viz::Renderer &draw,
                                 int idx, int total) {
        struct Seed {
            float x;
            float z;
            viz::Color ball;
            viz::Color trail;
            const char *tag;
        };
        const std::array<Seed, 4> seeds = {{
            {3.15f, 2.75f, viz::Color::orange(), viz::Color::white(), "A"},
            {-3.10f, 2.60f, viz::Color::cyan(), viz::Color::yellow(), "B"},
            {-2.85f, -2.95f, viz::Color::green(), viz::Color::white(), "C"},
            {2.95f, -2.80f, viz::Color::yellow(), viz::Color::cyan(), "D"},
        }};

        return capture_scene(
            window, draw, idx, total, "04_gradient_descent_race", 0.52f,
            [&](float u) {
                viz::Camera3D cam;
                cam.target = {0.0f, 0.15f, 0.0f};
                cam.distance = 11.4f;
                cam.pitch = 0.58f;
                cam.yaw = 0.55f + 0.48f * std::sin(u * kTwoPi);
                draw.set_camera(cam);

                draw.surface_3d(
                    [](float sx, float sz) { return landscape_loss(sx, sz); },
                    -4.0f, 4.0f, -4.0f, 4.0f, 80, 80, false);

                const int steps = static_cast<int>(
                    std::round(u * static_cast<float>(kVideoFrames)));
                for (const Seed &sd : seeds) {
                    const OptimizerRun opt = run_momentum_gd(sd.x, sd.z, steps);
                    draw.polyline_3d(opt.trail, sd.trail);
                    const float surf_y = landscape_loss(opt.px, opt.pz);
                    const viz::Vec3 ball{opt.px, surf_y + 0.21f, opt.pz};
                    draw.sphere_3d(ball, 0.21f, sd.ball, true);
                    draw.arrow_3d(ball,
                                  {ball.x - opt.grad.x * 0.55f, ball.y,
                                   ball.z - opt.grad.y * 0.55f},
                                  viz::Color::green(), 0.20f);

                    char lbl[32];
                    std::snprintf(lbl, sizeof(lbl), "%s: %.2f", sd.tag,
                                  static_cast<double>(surf_y));
                    draw.label_3d({ball.x, ball.y + 0.42f, ball.z}, lbl,
                                  viz::Color::white());
                }
            });
    }

    // -----------------------------------------------------------------------------
    // 5. 2D Multi-Vortex Flow Field, RK4 Streamlines & Animated Particles
    // -----------------------------------------------------------------------------
    bool run_2d_vortex_flow_scene(viz::Window &window, viz::Renderer &draw,
                                  int idx, int total) {
        constexpr float kMinX = -6.8f;
        constexpr float kMaxX = 6.8f;
        constexpr float kMinY = -3.8f;
        constexpr float kMaxY = 3.8f;
        constexpr int kCols = 128;
        constexpr int kRows = 72;

        struct Vortex {
            float x;
            float y;
            float gamma;
        };
        const std::array<Vortex, 3> vortices = {{
            {-2.6f, 0.95f, 2.1f},
            {2.5f, 1.05f, -2.0f},
            {0.1f, -1.45f, 1.8f},
        }};

        auto stream_fn = [&](float fx, float fy) -> float {
            float psi = 0.22f * fy - 0.04f * fx;
            for (const Vortex &v : vortices) {
                const float dx = fx - v.x;
                const float dy = fy - v.y;
                psi += 0.5f * v.gamma * std::log(dx * dx + dy * dy + 0.35f);
            }
            return psi;
        };

        auto flow_vel = [&](float fx, float fy) -> viz::Vec2 {
            float vx = -0.22f;
            float vy = -0.04f;
            for (const Vortex &v : vortices) {
                const float dx = fx - v.x;
                const float dy = fy - v.y;
                const float denom = dx * dx + dy * dy + 0.35f;
                vx -= v.gamma * dy / denom;
                vy += v.gamma * dx / denom;
            }
            return {vx, vy};
        };

        std::vector<float> hm_vals;
        hm_vals.reserve(static_cast<std::size_t>(kCols * kRows));
        const float cell_w = (kMaxX - kMinX) / static_cast<float>(kCols);
        const float cell_h = (kMaxY - kMinY) / static_cast<float>(kRows);
        for (int r = 0; r < kRows; ++r) {
            const float cy = kMinY + (static_cast<float>(r) + 0.5f) * cell_h;
            for (int c = 0; c < kCols; ++c) {
                const float cx =
                    kMinX + (static_cast<float>(c) + 0.5f) * cell_w;
                hm_vals.push_back(stream_fn(cx, cy));
            }
        }

        auto integrate_streamline = [&](viz::Vec2 seed, int steps, float ds) {
            std::vector<viz::Vec2> line;
            line.reserve(static_cast<std::size_t>(steps + 1));
            viz::Vec2 p = seed;
            line.push_back(p);

            auto unit_vel = [&](viz::Vec2 q) -> viz::Vec2 {
                const viz::Vec2 v = flow_vel(q.x, q.y);
                const float len = std::sqrt(v.x * v.x + v.y * v.y);
                return len > 1e-5f ? viz::Vec2{v.x / len, v.y / len}
                                   : viz::Vec2{1.0f, 0.0f};
            };

            for (int i = 0; i < steps; ++i) {
                const viz::Vec2 k1 = unit_vel(p);
                const viz::Vec2 k2 =
                    unit_vel({p.x + 0.5f * ds * k1.x, p.y + 0.5f * ds * k1.y});
                const viz::Vec2 k3 =
                    unit_vel({p.x + 0.5f * ds * k2.x, p.y + 0.5f * ds * k2.y});
                const viz::Vec2 k4 =
                    unit_vel({p.x + ds * k3.x, p.y + ds * k3.y});
                p.x += (ds / 6.0f) * (k1.x + 2.0f * k2.x + 2.0f * k3.x + k4.x);
                p.y += (ds / 6.0f) * (k1.y + 2.0f * k2.y + 2.0f * k3.y + k4.y);
                line.push_back(p);
                if (p.x < kMinX || p.x > kMaxX || p.y < kMinY || p.y > kMaxY) {
                    break;
                }
            }
            return line;
        };

        const std::vector<viz::Vec2> seeds = {
            {-5.8f, 3.1f},  {-5.8f, 2.0f},  {-5.8f, 0.8f}, {-5.8f, -0.4f},
            {-5.8f, -1.6f}, {-5.8f, -2.8f}, {-2.6f, 2.3f}, {-2.6f, -0.3f},
            {2.5f, 2.4f},   {2.5f, -0.3f},  {0.1f, -2.8f}, {0.1f, -0.2f},
            {4.8f, 2.8f},   {4.8f, -2.8f},
        };

        std::vector<std::vector<viz::Vec2>> streamlines;
        streamlines.reserve(seeds.size());
        for (const viz::Vec2 &sd : seeds) {
            streamlines.push_back(integrate_streamline(sd, 95, 0.12f));
        }

        return capture_scene(
            window, draw, idx, total, "05_2d_vortex_flow", 0.30f, [&](float u) {
                viz::Camera2D cam;
                cam.center = {0.0f, 0.0f};
                cam.view_height = 8.2f;
                draw.set_camera(cam);

                draw.heatmap_2d(hm_vals, kCols, kRows, {kMinX, kMinY},
                                {kMaxX, kMaxY});
                draw.vector_field_2d(
                    [&](float fx, float fy) -> viz::Vec2 {
                        const viz::Vec2 v = flow_vel(fx, fy);
                        const float len = std::sqrt(v.x * v.x + v.y * v.y);
                        return len > 1e-5f ? viz::Vec2{v.x / len, v.y / len}
                                           : viz::Vec2{0.0f, 0.0f};
                    },
                    {kMinX + 0.35f, kMinY + 0.35f},
                    {kMaxX - 0.35f, kMaxY - 0.35f}, 20, 11, 0.38f,
                    viz::Color::white().with_alpha(0.35f));

                for (std::size_t i = 0; i < streamlines.size(); ++i) {
                    const auto &sl = streamlines[i];
                    draw.polyline_2d(sl, viz::Color::white().with_alpha(0.75f),
                                     0.042f, false);
                    if (sl.size() >= 2) {
                        const float offset = static_cast<float>(i) * 0.23f;
                        const float frac = std::fmod(u + offset, 1.0f);
                        const float f_idx =
                            frac * static_cast<float>(sl.size() - 1);
                        const auto i0 =
                            static_cast<std::size_t>(std::floor(f_idx));
                        const auto i1 = std::min(i0 + 1, sl.size() - 1);
                        const float alpha = f_idx - static_cast<float>(i0);
                        const viz::Vec2 bead{
                            sl[i0].x + (sl[i1].x - sl[i0].x) * alpha,
                            sl[i0].y + (sl[i1].y - sl[i0].y) * alpha,
                        };
                        draw.circle_2d(bead, 0.11f, viz::Color::yellow(), true,
                                       16);
                    }
                }

                for (const Vortex &v : vortices) {
                    const viz::Color col = v.gamma > 0.0f ? viz::Color::orange()
                                                          : viz::Color::cyan();
                    draw.circle_2d({v.x, v.y}, 0.22f, col, true, 24);
                    draw.circle_2d({v.x, v.y}, 0.32f, viz::Color::white(),
                                   false, 24);
                    draw.label_2d({v.x + 0.36f, v.y + 0.12f},
                                  v.gamma > 0.0f ? "+Gamma" : "-Gamma",
                                  viz::Color::white());
                }
            });
    }

    // -----------------------------------------------------------------------------
    // 6. 2D Fourier Epicycles Synthesizing a Square Wave
    // -----------------------------------------------------------------------------
    bool run_fourier_epicycles_scene(viz::Window &window, viz::Renderer &draw,
                                     int idx, int total) {
        constexpr int kHarmonics = 6;
        constexpr float kScale = 1.65f;
        constexpr float kOriginX = -3.3f;
        constexpr float kOriginY = 0.0f;
        constexpr float kWaveX0 = 0.1f;
        constexpr float kWaveX1 = 6.3f;

        return capture_scene(
            window, draw, idx, total, "06_2d_fourier_epicycles", 0.18f,
            [&](float u) {
                viz::Camera2D cam;
                cam.center = {0.4f, 0.0f};
                cam.view_height = 7.6f;
                draw.set_camera(cam);

                draw.grid_2d(8.0f, 1.0f, viz::Color::gray(0.17f));
                draw.line_2d({-6.5f, 0.0f}, {6.6f, 0.0f},
                             viz::Color::gray(0.32f), 0.02f);
                draw.line_2d({kWaveX0, -3.2f}, {kWaveX0, 3.2f},
                             viz::Color::gray(0.32f), 0.02f);

                const float theta = u * kTwoPi;
                viz::Vec2 cur{kOriginX, kOriginY};

                for (int k = 0; k < kHarmonics; ++k) {
                    const int n = 2 * k + 1;
                    const float amp =
                        kScale *
                        (4.0f / (static_cast<float>(n) * (kTwoPi * 0.5f)));
                    const float ang = static_cast<float>(n) * theta;

                    draw.circle_2d(cur, amp,
                                   viz::Color::cyan().with_alpha(0.45f), false,
                                   48);

                    const viz::Vec2 next{cur.x + amp * std::cos(ang),
                                         cur.y + amp * std::sin(ang)};
                    draw.line_2d(cur, next, viz::Color::white(), 0.035f);
                    draw.point_2d(next, viz::Color::orange(), 0.075f);
                    cur = next;
                }

                // Connecting beam from final epicycle tip to waveform start
                draw.line_2d(cur, {kWaveX0, cur.y},
                             viz::Color::yellow().with_alpha(0.85f), 0.032f);
                draw.circle_2d({kWaveX0, cur.y}, 0.11f, viz::Color::yellow(),
                               true, 18);

                // Ideal square wave reference + Fourier approximation wave
                constexpr int kSamples = 260;
                std::vector<viz::Vec2> approx_pts;
                std::vector<viz::Vec2> ideal_pts;
                approx_pts.reserve(kSamples);
                ideal_pts.reserve(kSamples);

                for (int i = 0; i < kSamples; ++i) {
                    const float frac = static_cast<float>(i) /
                                       static_cast<float>(kSamples - 1);
                    const float px = kWaveX0 + frac * (kWaveX1 - kWaveX0);
                    const float phi = theta - frac * kTwoPi * 2.0f;

                    float py = 0.0f;
                    for (int k = 0; k < kHarmonics; ++k) {
                        const int n = 2 * k + 1;
                        const float amp =
                            kScale *
                            (4.0f / (static_cast<float>(n) * (kTwoPi * 0.5f)));
                        py += amp * std::sin(static_cast<float>(n) * phi);
                    }
                    approx_pts.push_back({px, py});

                    const float s_ref =
                        std::sin(phi) >= 0.0f ? kScale : -kScale;
                    ideal_pts.push_back({px, s_ref});
                }

                draw.polyline_2d(ideal_pts, viz::Color::gray(0.35f), 0.025f,
                                 false);
                draw.polyline_2d(approx_pts, viz::Color::orange(), 0.065f,
                                 false);

                draw.label_2d({kOriginX - 1.55f, 2.85f},
                              "Fourier Epicycles (N = 6)", viz::Color::cyan());
                draw.label_2d({kWaveX0 + 0.3f, 2.85f},
                              "Synthesized Square Wave", viz::Color::orange());
            });
    }

    // -----------------------------------------------------------------------------
    // 7. Z3 SMT 3D Dodecahedron 3-Coloring
    // -----------------------------------------------------------------------------
    bool run_smt_dodecahedron_scene(viz::Window &window, viz::Renderer &draw,
                                    int idx, int total) {
        const float phi = (1.0f + std::sqrt(5.0f)) * 0.5f;
        const float inv = 1.0f / phi;
        constexpr float kScale = 1.55f;

        std::vector<viz::Vec3> verts;
        for (int sx : {-1, 1}) {
            for (int sy : {-1, 1}) {
                for (int sz : {-1, 1}) {
                    verts.push_back({static_cast<float>(sx) * kScale,
                                     static_cast<float>(sy) * kScale,
                                     static_cast<float>(sz) * kScale});
                }
            }
        }
        for (int s1 : {-1, 1}) {
            for (int s2 : {-1, 1}) {
                const float a = static_cast<float>(s1);
                const float b = static_cast<float>(s2);
                verts.push_back({0.0f, a * phi * kScale, b * inv * kScale});
                verts.push_back({a * inv * kScale, 0.0f, b * phi * kScale});
                verts.push_back({a * phi * kScale, b * inv * kScale, 0.0f});
            }
        }

        std::vector<std::array<std::size_t, 2>> edges;
        const float max_edge_len2 =
            (2.0f * kScale * kScale) *
            2.0f; // actual edge^2 = (2*inv*kScale)^2 = 1.528*kScale^2
        for (std::size_t i = 0; i < verts.size(); ++i) {
            for (std::size_t j = i + 1; j < verts.size(); ++j) {
                const float dx = verts[i].x - verts[j].x;
                const float dy = verts[i].y - verts[j].y;
                const float dz = verts[i].z - verts[j].z;
                if (dx * dx + dy * dy + dz * dz < max_edge_len2) {
                    edges.push_back({i, j});
                }
            }
        }

        struct ColoringPhase {
            std::size_t pinned_vert;
            std::vector<int> colors;
        };

        const std::array<viz::Color, 3> palette = {{
            viz::Color::cyan(),
            viz::Color::orange(),
            viz::Color::green(),
        }};

        std::vector<ColoringPhase> phases;
        for (int p = 0; p < 3; ++p) {
            viz::smt::Solver s;
            std::vector<viz::smt::Expr> cvars;
            cvars.reserve(verts.size());
            for (std::size_t i = 0; i < verts.size(); ++i) {
                auto cv = s.int_var("c" + std::to_string(i));
                s.add(cv >= 0 && cv <= 2);
                cvars.push_back(cv);
            }
            for (const auto &e : edges) {
                s.add(cvars[e[0]] != cvars[e[1]]);
            }
            const std::size_t pin_v = static_cast<std::size_t>(p * 3);
            s.add(cvars[pin_v] == p);

            ColoringPhase cp;
            cp.pinned_vert = pin_v;
            cp.colors.assign(verts.size(), 0);
            if (s.solve() == viz::smt::Status::Sat) {
                for (std::size_t i = 0; i < verts.size(); ++i) {
                    cp.colors[i] = static_cast<int>(s.get_int(cvars[i]));
                }
            }
            phases.push_back(std::move(cp));
        }

        return capture_scene(
            window, draw, idx, total, "07_smt_dodecahedron", 0.08f,
            [&](float u) {
                const std::size_t ph_idx =
                    std::min(static_cast<std::size_t>(
                                 u * static_cast<float>(phases.size())),
                             phases.size() - 1u);
                const ColoringPhase &ph = phases[ph_idx];

                viz::Camera3D cam;
                cam.target = {0.0f, 0.0f, 0.0f};
                cam.distance = 9.2f;
                cam.pitch = 0.38f;
                cam.yaw = 0.65f + u * kTwoPi;
                draw.set_camera(cam);

                draw.grid_3d(4.5f, 0.9f, viz::Color::gray(0.16f));

                for (const auto &e : edges) {
                    draw.cylinder_3d(verts[e[0]], verts[e[1]], 0.055f,
                                     viz::Color::gray(0.65f), true);
                }

                for (std::size_t i = 0; i < verts.size(); ++i) {
                    const viz::Color col =
                        palette[static_cast<std::size_t>(ph.colors[i] % 3)];
                    const bool pin = (i == ph.pinned_vert);
                    draw.sphere_3d(verts[i], pin ? 0.27f : 0.21f, col, true);
                    if (pin) {
                        draw.sphere_3d(verts[i], 0.34f, viz::Color::white(),
                                       false);
                        draw.label_3d(
                            {verts[i].x, verts[i].y + 0.45f, verts[i].z},
                            "Z3 PIN", viz::Color::white());
                    }
                }
            });
    }

    // -----------------------------------------------------------------------------
    // 8. Z3 SMT 3D Balanced Constraint Box Packer
    // -----------------------------------------------------------------------------
    struct PackerSpec {
        int w;
        int h;
        viz::Color color;
    };

    struct PackerSolution {
        std::vector<std::array<int, 2>> obstacles;
        std::vector<int> x;
        std::vector<int> y;
    };

    PackerSolution
    solve_packer(int grid_n, const std::vector<PackerSpec> &specs,
                 const std::vector<std::array<int, 2>> &obstacles) {
        auto try_solve = [&](bool balance_x, PackerSolution &out) -> bool {
            viz::smt::Solver s;
            std::vector<viz::smt::Expr> xs;
            std::vector<viz::smt::Expr> ys;
            std::vector<viz::smt::Expr> x_moments;
            int total_area = 0;

            for (std::size_t i = 0; i < specs.size(); ++i) {
                const PackerSpec &b = specs[i];
                auto vx = s.int_var("x" + std::to_string(i));
                auto vy = s.int_var("y" + std::to_string(i));
                s.add(vx >= 0 && vx <= grid_n - b.w);
                s.add(vy >= 0 && vy <= grid_n - b.h);
                xs.push_back(vx);
                ys.push_back(vy);

                const int area = b.w * b.h;
                total_area += area;
                x_moments.push_back(area * (2 * vx + b.w));
            }

            for (std::size_t i = 0; i < specs.size(); ++i) {
                for (std::size_t j = i + 1; j < specs.size(); ++j) {
                    s.add((xs[i] + specs[i].w <= xs[j]) ||
                          (xs[j] + specs[j].w <= xs[i]) ||
                          (ys[i] + specs[i].h <= ys[j]) ||
                          (ys[j] + specs[j].h <= ys[i]));
                }
            }

            for (const auto &obs : obstacles) {
                const int ox = obs[0];
                const int oy = obs[1];
                for (std::size_t i = 0; i < specs.size(); ++i) {
                    s.add((xs[i] + specs[i].w <= ox) || (xs[i] > ox) ||
                          (ys[i] + specs[i].h <= oy) || (ys[i] > oy));
                }
            }

            if (balance_x) {
                auto m_sum = viz::smt::sum(x_moments);
                s.add(m_sum >= total_area * grid_n - 3 &&
                      m_sum <= total_area * grid_n + 3);
            }

            if (s.solve() != viz::smt::Status::Sat) {
                return false;
            }

            out.obstacles = obstacles;
            out.x.resize(specs.size());
            out.y.resize(specs.size());
            for (std::size_t i = 0; i < specs.size(); ++i) {
                out.x[i] = static_cast<int>(s.get_int(xs[i]));
                out.y[i] = static_cast<int>(s.get_int(ys[i]));
            }
            return true;
        };

        PackerSolution sol;
        if (!try_solve(true, sol)) {
            try_solve(false, sol);
        }
        return sol;
    }

    bool run_smt_packer_scene(viz::Window &window, viz::Renderer &draw, int idx,
                              int total) {
        constexpr int kN = 8;
        const std::vector<PackerSpec> specs = {
            {3, 2, viz::Color::orange()}, {2, 2, viz::Color::blue()},
            {2, 3, viz::Color::green()},  {2, 1, viz::Color::cyan()},
            {1, 3, viz::Color::yellow()},
        };

        const std::vector<std::vector<std::array<int, 2>>> obstacle_phases = {
            {{3, 3}, {3, 4}, {4, 3}, {4, 4}},
            {{1, 1}, {1, 2}, {6, 5}, {6, 6}},
            {{2, 5}, {3, 5}, {5, 2}, {5, 3}},
            {{0, 3}, {0, 4}, {7, 3}, {7, 4}},
        };

        std::vector<PackerSolution> solutions;
        solutions.reserve(obstacle_phases.size());
        for (const auto &obs : obstacle_phases) {
            solutions.push_back(solve_packer(kN, specs, obs));
        }

        return capture_scene(
            window, draw, idx, total, "08_smt_box_packer", 0.05f, [&](float u) {
                const std::size_t ph_idx =
                    std::min(static_cast<std::size_t>(
                                 u * static_cast<float>(solutions.size())),
                             solutions.size() - 1u);
                const PackerSolution &sol = solutions[ph_idx];

                viz::Camera3D cam;
                cam.target = {4.0f, 0.25f, 4.0f};
                cam.distance = 12.8f;
                cam.pitch = 0.62f;
                cam.yaw = 0.62f + u * kTwoPi;
                draw.set_camera(cam);

                for (int i = 0; i <= kN; ++i) {
                    const float f = static_cast<float>(i);
                    draw.line_3d({f, 0.0f, 0.0f},
                                 {f, 0.0f, static_cast<float>(kN)},
                                 viz::Color::gray(0.30f));
                    draw.line_3d({0.0f, 0.0f, f},
                                 {static_cast<float>(kN), 0.0f, f},
                                 viz::Color::gray(0.30f));
                }
                draw.box_3d({4.0f, 0.0f, 4.0f}, {8.0f, 0.02f, 8.0f},
                            viz::Color::gray(0.65f), false, false);

                for (const auto &obs : sol.obstacles) {
                    draw.box_3d({static_cast<float>(obs[0]) + 0.5f, 0.25f,
                                 static_cast<float>(obs[1]) + 0.5f},
                                {0.88f, 0.50f, 0.88f}, viz::Color::red(), true);
                }

                for (std::size_t i = 0; i < specs.size(); ++i) {
                    const float w = static_cast<float>(specs[i].w);
                    const float h = static_cast<float>(specs[i].h);
                    const float cx = static_cast<float>(sol.x[i]) + w * 0.5f;
                    const float cz = static_cast<float>(sol.y[i]) + h * 0.5f;
                    draw.box_3d({cx, 0.45f, cz}, {w - 0.1f, 0.9f, h - 0.1f},
                                specs[i].color, true);

                    char lbl[32];
                    std::snprintf(lbl, sizeof(lbl), "B%zu (%dx%d)", i,
                                  specs[i].w, specs[i].h);
                    draw.label_3d({cx, 1.08f, cz}, lbl, viz::Color::white());
                }
            });
    }

} // namespace

// Linker compatibility stub for other *.cpp files globbed in
// examples/CMakeLists.txt
struct Demo;
struct DemoEntry {
    const char *name;
    const char *description;
    std::unique_ptr<Demo> (*create)();
};
std::vector<DemoEntry> &demo_registry() {
    static std::vector<DemoEntry> entries;
    return entries;
}

int main() {
    std::filesystem::create_directories(kOutDir);

    viz::WindowDesc win_desc;
    win_desc.title = "Viz Gallery Generator";
    win_desc.width = kWidth;
    win_desc.height = kHeight;
    win_desc.vsync = kVsync;
    win_desc.gpu = viz::GpuPreference::Auto;
    win_desc.fullscreen = true;
    win_desc.ui_scale = 1.6f;

    {
        viz::Window window(win_desc);
        viz::Renderer draw(window);

        warmup_window(window, 5);

        constexpr int kTotalScenes = 8;
        bool ok = true;

        ok = ok && run_interference_scene(window, draw, 1, kTotalScenes);
        ok = ok && run_lorenz_scene(window, draw, 2, kTotalScenes);
        ok = ok && run_torus_field_scene(window, draw, 3, kTotalScenes);
        ok = ok && run_gradient_race_scene(window, draw, 4, kTotalScenes);
        ok = ok && run_2d_vortex_flow_scene(window, draw, 5, kTotalScenes);
        ok = ok && run_fourier_epicycles_scene(window, draw, 6, kTotalScenes);
        ok = ok && run_smt_dodecahedron_scene(window, draw, 7, kTotalScenes);
        ok = ok && run_smt_packer_scene(window, draw, 8, kTotalScenes);

        if (!ok) {
            std::fprintf(stdout, "Capture interrupted early.\n");
        }
    } // ~Window() waits for all background PNG & ffmpeg video writes to finish

    std::fprintf(stdout, "Gallery assets written to: %s\n",
                 std::filesystem::absolute(kOutDir).string().c_str());
    return 0;
}
