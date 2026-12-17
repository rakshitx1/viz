#pragma once

#include "viz/window.hpp"

#include "DeviceContext.h"
#include "ImGuiImplDiligent.hpp"
#include "RefCntAutoPtr.hpp"
#include "RenderDevice.h"
#include "SwapChain.h"
#include <GLFW/glfw3.h>

#include <array>
#include <cstddef>
#include <memory>

namespace viz {

    struct Window::Impl {
        WindowDesc desc;
        GLFWwindow *handle = nullptr;
        int fb_width = 0;
        int fb_height = 0;
        bool frame_active = false;
        double last_time = 0.0;
        float dt = 1.0f / 60.0f;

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
        std::unique_ptr<Diligent::ImGuiImplDiligent> imgui;

        explicit Impl(const WindowDesc &init_desc);
        ~Impl();
        void destroy();

        static void on_scroll(GLFWwindow *win, double xoff, double yoff);
        static void on_mouse_button(GLFWwindow *win, int button, int action, int mods);
        static void on_cursor_pos(GLFWwindow *win, double x, double y);
        static void on_key(GLFWwindow *win, int key, int scancode, int action, int mods);
        static void on_char(GLFWwindow *win, unsigned int codepoint);
    };

} // namespace viz
