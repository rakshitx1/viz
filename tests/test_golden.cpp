#include "test_harness.hpp"
#include <viz/viz.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#if defined(__linux__)
#include <unistd.h>
#endif

namespace {

std::filesystem::path golden_dir() {
    if (!viz_test::golden_override().empty()) {
        return viz_test::golden_override();
    }
#ifdef __linux__
    char buf[4096];
    const ssize_t len = ::readlink("/proc/self/exe", buf, sizeof(buf) - 1);
    if (len > 0) {
        buf[len] = '\0';
        return std::filesystem::path(buf).parent_path() / "golden";
    }
#endif
    return "golden";
}

bool write_ppm_rgba(const std::filesystem::path& path, int w, int h, const std::vector<std::uint8_t>& rgba) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream ofs(path, std::ios::binary);
    if (!ofs) {
        return false;
    }
    ofs << "P6\n" << w << " " << h << "\n255\n";
    for (std::size_t i = 0; i + 3 < rgba.size(); i += 4) {
        ofs.write(reinterpret_cast<const char*>(&rgba[i]), 3);
    }
    return static_cast<bool>(ofs);
}

bool read_ppm_rgb(const std::filesystem::path& path, int& out_w, int& out_h, std::vector<std::uint8_t>& out_rgb) {
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs) {
        return false;
    }
    std::string magic;
    int maxval = 0;
    ifs >> magic >> out_w >> out_h >> maxval;
    if (magic != "P6" || out_w <= 0 || out_h <= 0 || maxval != 255) {
        return false;
    }
    ifs.get(); // consume single whitespace byte after header
    out_rgb.resize(static_cast<std::size_t>(out_w) * static_cast<std::size_t>(out_h) * 3u);
    ifs.read(reinterpret_cast<char*>(out_rgb.data()), static_cast<std::streamsize>(out_rgb.size()));
    return static_cast<bool>(ifs);
}

void check_golden_image(const std::string& name, int w, int h, const std::vector<std::uint8_t>& rgba) {
    const std::filesystem::path path = golden_dir() / (name + ".ppm");

    if (viz_test::update_golden_flag()) {
        if (write_ppm_rgba(path, w, h, rgba)) {
            std::fprintf(stdout, "  updated golden %s\n", path.string().c_str());
        } else {
            std::fprintf(stderr, "  FAIL writing golden %s\n", path.string().c_str());
            viz_test::fail_count()++;
        }
        return;
    }

    int ref_w = 0;
    int ref_h = 0;
    std::vector<std::uint8_t> ref_rgb;
    if (!read_ppm_rgb(path, ref_w, ref_h, ref_rgb)) {
        std::fprintf(stderr, "  FAIL golden %s missing/invalid — run with --update-golden --golden tests/golden once.\n", path.string().c_str());
        viz_test::fail_count()++;
        return;
    }

    if (ref_w != w || ref_h != h) {
        std::fprintf(stderr, "  FAIL golden %s dimension mismatch (%dx%d vs %dx%d)\n", name.c_str(), w, h, ref_w, ref_h);
        viz_test::fail_count()++;
        return;
    }

    constexpr int kChannelTol = 8;
    const std::size_t num_pixels = static_cast<std::size_t>(w) * static_cast<std::size_t>(h);
    std::size_t bad_pixels = 0;
    int worst_diff = 0;

    for (std::size_t p = 0; p < num_pixels; ++p) {
        const std::size_t si = p * 4u;
        const std::size_t ri = p * 3u;
        const int d0 = std::abs(static_cast<int>(rgba[si + 0]) - static_cast<int>(ref_rgb[ri + 0]));
        const int d1 = std::abs(static_cast<int>(rgba[si + 1]) - static_cast<int>(ref_rgb[ri + 1]));
        const int d2 = std::abs(static_cast<int>(rgba[si + 2]) - static_cast<int>(ref_rgb[ri + 2]));
        const int d = std::max({d0, d1, d2});
        worst_diff = std::max(worst_diff, d);
        if (d > kChannelTol) {
            ++bad_pixels;
        }
    }

    const double bad_ratio = static_cast<double>(bad_pixels) / static_cast<double>(num_pixels);
    if (bad_ratio > 0.005) {
        std::fprintf(stderr, "  FAIL golden %s: %zu/%zu pixels differed > %d (worst=%d)\n", name.c_str(), bad_pixels, num_pixels, kChannelTol, worst_diff);
        viz_test::fail_count()++;
    }
}

template <typename Fn>
std::vector<std::uint8_t> render_scene_rgba(int w, int h, Fn&& render_scene) {
    viz::WindowDesc desc;
    desc.title = "VizTest";
    desc.width = w;
    desc.height = h;
    desc.vsync = false;
    desc.gpu = viz::GpuPreference::Auto;
    desc.fullscreen = false;
    desc.ui_scale = 1.0f;
    desc.headless = true;

    viz::Window window(desc);
    viz::Renderer draw(window);

    for (int i = 0; i < 2; ++i) {
        window.begin_frame({0.09f, 0.10f, 0.13f, 1.0f});
        render_scene(draw);
        draw.flush();
        window.end_frame();
    }

    window.begin_frame({0.09f, 0.10f, 0.13f, 1.0f});
    render_scene(draw);
    draw.flush();
    window.end_frame();

    return window.readback_framebuffer();
}

} // namespace

TEST(GoldenSingleSphere) {
    constexpr int kW = 128;
    constexpr int kH = 128;
    const auto pixels = render_scene_rgba(kW, kH, [](viz::Renderer& d) {
        viz::Camera3D cam;
        cam.target = {0.0f, 0.0f, 0.0f};
        cam.distance = 5.0f;
        d.set_camera(cam);
        d.sphere_3d({0.0f, 0.0f, 0.0f}, 0.8f, viz::Color::orange(), true);
    });
    check_golden_image("single_sphere", kW, kH, pixels);
}

TEST(GoldenGridAxes) {
    constexpr int kW = 128;
    constexpr int kH = 128;
    const auto pixels = render_scene_rgba(kW, kH, [](viz::Renderer& d) {
        viz::Camera3D cam;
        cam.target = {0.0f, 0.0f, 0.0f};
        cam.distance = 6.0f;
        d.set_camera(cam);
        d.grid_3d(4.0f, 1.0f, viz::Color::gray(0.3f));
        d.axes_3d(2.0f);
    });
    check_golden_image("grid_axes", kW, kH, pixels);
}

TEST(Golden2DRect) {
    constexpr int kW = 128;
    constexpr int kH = 128;
    const auto pixels = render_scene_rgba(kW, kH, [](viz::Renderer& d) {
        viz::Camera2D cam;
        cam.center = {0.0f, 0.0f};
        cam.view_height = 4.0f;
        d.set_camera(cam);
        d.rect_2d({-1.0f, -0.5f}, {1.0f, 0.5f}, viz::Color::cyan(), true);
    });
    check_golden_image("rect_2d", kW, kH, pixels);
}
