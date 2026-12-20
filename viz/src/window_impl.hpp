#pragma once

#include "viz/window.hpp"

#include "DeviceContext.h"
#include "Fence.h"
#include "ImGuiImplDiligent.hpp"
#include "RefCntAutoPtr.hpp"
#include "RenderDevice.h"
#include "SwapChain.h"
#include "Texture.h"
#include "imgui.h"
#include <GLFW/glfw3.h>

#include <array>
#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <sys/types.h>
#include <thread>
#include <vector>

namespace viz {

struct PhotoJob {
    std::string path;
    int w = 0;
    int h = 0;
    bool is_bgra = false;
    std::vector<std::uint8_t> raw;
};

struct VideoSession {
    VideoDesc desc{};
    std::string path;
    int w = 0;
    int h = 0;
    bool is_bgra = true;
    std::uint64_t frame_count = 0;

    int ffmpeg_stdin_fd = -1;
    pid_t ffmpeg_pid = -1;

    std::thread writer_thread;
    std::mutex mutex;
    std::condition_variable cv;
    std::deque<std::vector<std::uint8_t>> queue;
    std::deque<std::vector<std::uint8_t>> free_buffers;
    bool stop_requested = false;
    std::atomic<bool> pipe_failed{false};

    std::vector<std::uint8_t> acquire_buffer(std::size_t bytes);
    void enqueue(std::vector<std::uint8_t>&& buf);
    void writer_loop();
};

struct FinalizerTask {
    std::thread thread;
    std::shared_ptr<std::atomic<bool>> done;
};

struct Window::Impl {
    WindowDesc desc;
    GLFWwindow* handle = nullptr;
    int fb_width = 0;
    int fb_height = 0;
    bool frame_active = false;
    double last_time = 0.0;
    float dt = 1.0f / 60.0f;
    std::uint64_t frame_index = 0;

    Vec2 mouse_pos = {0.0f, 0.0f};
    Vec2 mouse_delta = {0.0f, 0.0f};
    float scroll_accum = 0.0f;
    float scroll_delta = 0.0f;
    bool first_mouse = true;

    std::array<bool, 3> cur_mouse{};
    std::array<bool, 3> prev_mouse{};
    std::array<bool, static_cast<std::size_t>(Key::Count)> cur_keys{};
    std::array<bool, static_cast<std::size_t>(Key::Count)> prev_keys{};

    Diligent::RefCntAutoPtr<Diligent::IRenderDevice> device;
    Diligent::RefCntAutoPtr<Diligent::IDeviceContext> context;
    Diligent::RefCntAutoPtr<Diligent::ISwapChain> swap_chain;
    Diligent::RefCntAutoPtr<Diligent::ITexture> offscreen_color;
    Diligent::RefCntAutoPtr<Diligent::ITexture> offscreen_depth;
    Diligent::ITextureView* offscreen_rtv = nullptr;
    Diligent::ITextureView* offscreen_dsv = nullptr;
    Diligent::RefCntAutoPtr<Diligent::IFence> headless_fence;

    Diligent::Uint32 sample_count = 1;
    Diligent::RefCntAutoPtr<Diligent::ITexture> msaa_color;
    Diligent::RefCntAutoPtr<Diligent::ITexture> msaa_depth;
    Diligent::ITextureView* msaa_rtv = nullptr;
    Diligent::ITextureView* msaa_dsv = nullptr;

    Diligent::ITextureView* resolved_rtv() const {
        return offscreen_rtv ? offscreen_rtv : (swap_chain ? swap_chain->GetCurrentBackBufferRTV() : nullptr);
    }
    Diligent::ITextureView* current_rtv() const {
        return msaa_rtv ? msaa_rtv : resolved_rtv();
    }
    Diligent::ITextureView* current_dsv() const {
        if (msaa_dsv) {
            return msaa_dsv;
        }
        return offscreen_dsv ? offscreen_dsv : (swap_chain ? swap_chain->GetDepthBufferDSV() : nullptr);
    }
    bool has_render_target() const {
        return swap_chain != nullptr || offscreen_rtv != nullptr;
    }
    Diligent::TEXTURE_FORMAT color_format() const {
        if (swap_chain) {
            return swap_chain->GetDesc().ColorBufferFormat;
        }
        if (offscreen_color) {
            return offscreen_color->GetDesc().Format;
        }
        return Diligent::TEX_FORMAT_RGBA8_UNORM_SRGB;
    }
    Diligent::TEXTURE_FORMAT depth_format() const {
        if (swap_chain) {
            return swap_chain->GetDesc().DepthBufferFormat;
        }
        return Diligent::TEX_FORMAT_D32_FLOAT;
    }

    void create_msaa_targets();
    void release_msaa_targets();

    std::unique_ptr<Diligent::ImGuiImplDiligent> imgui;
    ImGuiStyle base_imgui_style{};
    float applied_ui_scale = 0.0f;
    float applied_fb_scale = 1.0f;

    float compute_ui_scale(int win_w, int win_h, int cur_fb_w, int cur_fb_h) const;
    void apply_ui_scale(float scale, float fb_scale);

    bool pending_screenshot = false;
    bool screenshot_include_ui = true;
    std::string screenshot_path;

    Diligent::RefCntAutoPtr<Diligent::ITexture> screenshot_staging;
    Diligent::RefCntAutoPtr<Diligent::IFence> screenshot_fence;
    std::uint64_t screenshot_fence_val = 0;
    bool screenshot_gpu_in_flight = false;
    int screenshot_w = 0;
    int screenshot_h = 0;
    bool screenshot_is_bgra = false;
    std::string screenshot_inflight_path;

    std::mutex photo_mutex;
    std::condition_variable photo_cv;
    std::deque<PhotoJob> photo_queue;
    bool photo_stop = false;
    std::thread photo_thread;

    static constexpr std::size_t kStagingRing = 3;
    bool recording = false;
    std::shared_ptr<VideoSession> rec_session;
    double rec_start_time = 0.0;

    std::array<Diligent::RefCntAutoPtr<Diligent::ITexture>, kStagingRing> rec_staging;
    std::array<Diligent::RefCntAutoPtr<Diligent::IFence>, kStagingRing> rec_fences;
    std::array<std::uint64_t, kStagingRing> rec_slot_fence_val{};
    std::uint64_t rec_fence_counter = 0;
    std::array<bool, kStagingRing> rec_slot_in_flight{};

    std::vector<FinalizerTask> finalizer_threads;

    std::mutex status_mutex;
    std::string status_notice;
    std::atomic<int> active_saves{0};
    bool title_showing_saving = false;

    explicit Impl(const WindowDesc& init_desc);
    ~Impl();
    void destroy();

    void push_status(std::string msg);
    std::string make_default_path(const char* ext) const;

    void harvest_screenshot_if_ready(bool wait);
    void dispatch_screenshot();
    void enqueue_photo_job(PhotoJob&& job);
    void photo_worker_loop();

    void submit_video_frame();
    void drain_video_ring();
    void prune_finished_finalizers();
    void stop_recording();

    static void on_scroll(GLFWwindow* win, double xoff, double yoff);
    static void on_mouse_button(GLFWwindow* win, int button, int action, int mods);
    static void on_cursor_pos(GLFWwindow* win, double x, double y);
    static void on_key(GLFWwindow* win, int key, int scancode, int action, int mods);
    static void on_char(GLFWwindow* win, unsigned int codepoint);
};

} // namespace viz
