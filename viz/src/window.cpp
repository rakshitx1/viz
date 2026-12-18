#include "window_impl.hpp"

#if defined(VIZ_PLATFORM_LINUX)
#define GLFW_EXPOSE_NATIVE_X11
#include <GLFW/glfw3native.h>
#endif

#include "EngineFactoryOpenGL.h"
#include "EngineFactoryVk.h"
#include "NativeWindow.h"
#include "imgui.h"

#include <atomic>
#include <cstdio>
#include <cstring>
#include <stdexcept>

namespace viz {

    namespace {

        std::atomic<int> g_window_count{0};

        void diligent_log_callback(Diligent::DEBUG_MESSAGE_SEVERITY severity, const Diligent::Char *message, const Diligent::Char * /*function*/, const Diligent::Char * /*file*/, int /*line*/) {
            if (severity < Diligent::DEBUG_MESSAGE_SEVERITY_WARNING) {
                return;
            }
            if (severity == Diligent::DEBUG_MESSAGE_SEVERITY_WARNING && message) {
                if (std::strstr(message, "SetCurrentThreadName is not implemented") != nullptr || std::strstr(message, "is less than the header version") != nullptr) {
                    return;
                }
            }
            const char *level = (severity == Diligent::DEBUG_MESSAGE_SEVERITY_WARNING) ? "Warning" : "Error";
            std::fprintf(stderr, "Viz [%s]: %s\n", level, message ? message : "");
        }

        void ensure_glfw_init() {
            if (g_window_count.fetch_add(1) == 0) {
#ifdef GLFW_PLATFORM_X11
                glfwInitHint(GLFW_PLATFORM, GLFW_PLATFORM_X11);
#endif
                if (glfwInit() != GLFW_TRUE) {
                    g_window_count.fetch_sub(1);
                    throw std::runtime_error("Failed to initialize GLFW");
                }
            }
        }

        void release_glfw() {
            if (g_window_count.fetch_sub(1) == 1) {
                glfwTerminate();
            }
        }

        int to_glfw_key(Key key) {
            switch (key) {
            case Key::A:
                return GLFW_KEY_A;
            case Key::B:
                return GLFW_KEY_B;
            case Key::C:
                return GLFW_KEY_C;
            case Key::D:
                return GLFW_KEY_D;
            case Key::E:
                return GLFW_KEY_E;
            case Key::F:
                return GLFW_KEY_F;
            case Key::G:
                return GLFW_KEY_G;
            case Key::H:
                return GLFW_KEY_H;
            case Key::I:
                return GLFW_KEY_I;
            case Key::J:
                return GLFW_KEY_J;
            case Key::K:
                return GLFW_KEY_K;
            case Key::L:
                return GLFW_KEY_L;
            case Key::M:
                return GLFW_KEY_M;
            case Key::N:
                return GLFW_KEY_N;
            case Key::O:
                return GLFW_KEY_O;
            case Key::P:
                return GLFW_KEY_P;
            case Key::Q:
                return GLFW_KEY_Q;
            case Key::R:
                return GLFW_KEY_R;
            case Key::S:
                return GLFW_KEY_S;
            case Key::T:
                return GLFW_KEY_T;
            case Key::U:
                return GLFW_KEY_U;
            case Key::V:
                return GLFW_KEY_V;
            case Key::W:
                return GLFW_KEY_W;
            case Key::X:
                return GLFW_KEY_X;
            case Key::Y:
                return GLFW_KEY_Y;
            case Key::Z:
                return GLFW_KEY_Z;
            case Key::Num0:
                return GLFW_KEY_0;
            case Key::Num1:
                return GLFW_KEY_1;
            case Key::Num2:
                return GLFW_KEY_2;
            case Key::Num3:
                return GLFW_KEY_3;
            case Key::Num4:
                return GLFW_KEY_4;
            case Key::Num5:
                return GLFW_KEY_5;
            case Key::Num6:
                return GLFW_KEY_6;
            case Key::Num7:
                return GLFW_KEY_7;
            case Key::Num8:
                return GLFW_KEY_8;
            case Key::Num9:
                return GLFW_KEY_9;
            case Key::Space:
                return GLFW_KEY_SPACE;
            case Key::Enter:
                return GLFW_KEY_ENTER;
            case Key::Escape:
                return GLFW_KEY_ESCAPE;
            case Key::Tab:
                return GLFW_KEY_TAB;
            case Key::Backspace:
                return GLFW_KEY_BACKSPACE;
            case Key::Delete:
                return GLFW_KEY_DELETE;
            case Key::Left:
                return GLFW_KEY_LEFT;
            case Key::Right:
                return GLFW_KEY_RIGHT;
            case Key::Up:
                return GLFW_KEY_UP;
            case Key::Down:
                return GLFW_KEY_DOWN;
            case Key::LeftShift:
                return GLFW_KEY_LEFT_SHIFT;
            case Key::RightShift:
                return GLFW_KEY_RIGHT_SHIFT;
            case Key::LeftControl:
                return GLFW_KEY_LEFT_CONTROL;
            case Key::RightControl:
                return GLFW_KEY_RIGHT_CONTROL;
            case Key::LeftAlt:
                return GLFW_KEY_LEFT_ALT;
            case Key::RightAlt:
                return GLFW_KEY_RIGHT_ALT;
            case Key::F1:
                return GLFW_KEY_F1;
            case Key::F2:
                return GLFW_KEY_F2;
            case Key::F3:
                return GLFW_KEY_F3;
            case Key::F4:
                return GLFW_KEY_F4;
            case Key::F5:
                return GLFW_KEY_F5;
            case Key::F6:
                return GLFW_KEY_F6;
            case Key::F7:
                return GLFW_KEY_F7;
            case Key::F8:
                return GLFW_KEY_F8;
            case Key::F9:
                return GLFW_KEY_F9;
            case Key::F10:
                return GLFW_KEY_F10;
            case Key::F11:
                return GLFW_KEY_F11;
            case Key::F12:
                return GLFW_KEY_F12;
            case Key::Count:
            default:
                return GLFW_KEY_UNKNOWN;
            }
        }

        ImGuiKey glfw_key_to_imgui(int key) {
            switch (key) {
            case GLFW_KEY_TAB:
                return ImGuiKey_Tab;
            case GLFW_KEY_LEFT:
                return ImGuiKey_LeftArrow;
            case GLFW_KEY_RIGHT:
                return ImGuiKey_RightArrow;
            case GLFW_KEY_UP:
                return ImGuiKey_UpArrow;
            case GLFW_KEY_DOWN:
                return ImGuiKey_DownArrow;
            case GLFW_KEY_PAGE_UP:
                return ImGuiKey_PageUp;
            case GLFW_KEY_PAGE_DOWN:
                return ImGuiKey_PageDown;
            case GLFW_KEY_HOME:
                return ImGuiKey_Home;
            case GLFW_KEY_END:
                return ImGuiKey_End;
            case GLFW_KEY_INSERT:
                return ImGuiKey_Insert;
            case GLFW_KEY_DELETE:
                return ImGuiKey_Delete;
            case GLFW_KEY_BACKSPACE:
                return ImGuiKey_Backspace;
            case GLFW_KEY_SPACE:
                return ImGuiKey_Space;
            case GLFW_KEY_ENTER:
                return ImGuiKey_Enter;
            case GLFW_KEY_ESCAPE:
                return ImGuiKey_Escape;
            case GLFW_KEY_LEFT_CONTROL:
                return ImGuiKey_LeftCtrl;
            case GLFW_KEY_RIGHT_CONTROL:
                return ImGuiKey_RightCtrl;
            case GLFW_KEY_LEFT_SHIFT:
                return ImGuiKey_LeftShift;
            case GLFW_KEY_RIGHT_SHIFT:
                return ImGuiKey_RightShift;
            case GLFW_KEY_LEFT_ALT:
                return ImGuiKey_LeftAlt;
            case GLFW_KEY_RIGHT_ALT:
                return ImGuiKey_RightAlt;
            case GLFW_KEY_0:
                return ImGuiKey_0;
            case GLFW_KEY_1:
                return ImGuiKey_1;
            case GLFW_KEY_2:
                return ImGuiKey_2;
            case GLFW_KEY_3:
                return ImGuiKey_3;
            case GLFW_KEY_4:
                return ImGuiKey_4;
            case GLFW_KEY_5:
                return ImGuiKey_5;
            case GLFW_KEY_6:
                return ImGuiKey_6;
            case GLFW_KEY_7:
                return ImGuiKey_7;
            case GLFW_KEY_8:
                return ImGuiKey_8;
            case GLFW_KEY_9:
                return ImGuiKey_9;
            case GLFW_KEY_A:
                return ImGuiKey_A;
            case GLFW_KEY_C:
                return ImGuiKey_C;
            case GLFW_KEY_V:
                return ImGuiKey_V;
            case GLFW_KEY_X:
                return ImGuiKey_X;
            case GLFW_KEY_Y:
                return ImGuiKey_Y;
            case GLFW_KEY_Z:
                return ImGuiKey_Z;
            default:
                return ImGuiKey_None;
            }
        }

    } // namespace

    void Window::Impl::on_scroll(GLFWwindow *win, double xoff, double yoff) {
        auto *impl = static_cast<Impl *>(glfwGetWindowUserPointer(win));
        if (impl) {
            impl->scroll_accum += static_cast<float>(yoff);
        }
        if (ImGui::GetCurrentContext()) {
            ImGui::GetIO().AddMouseWheelEvent(static_cast<float>(xoff), static_cast<float>(yoff));
        }
    }

    void Window::Impl::on_mouse_button(GLFWwindow *win, int button, int action, int /*mods*/) {
        (void)win;
        if (ImGui::GetCurrentContext() && button >= 0 && button < 5) {
            ImGui::GetIO().AddMouseButtonEvent(button, action == GLFW_PRESS);
        }
    }

    void Window::Impl::on_cursor_pos(GLFWwindow *win, double x, double y) {
        (void)win;
        if (ImGui::GetCurrentContext()) {
            ImGui::GetIO().AddMousePosEvent(static_cast<float>(x), static_cast<float>(y));
        }
    }

    void Window::Impl::on_key(GLFWwindow *win, int key, int /*scancode*/, int action, int mods) {
        (void)win;
        if (!ImGui::GetCurrentContext() || (action != GLFW_PRESS && action != GLFW_RELEASE)) {
            return;
        }
        ImGuiIO &io = ImGui::GetIO();
        io.AddKeyEvent(ImGuiMod_Ctrl, (mods & GLFW_MOD_CONTROL) != 0);
        io.AddKeyEvent(ImGuiMod_Shift, (mods & GLFW_MOD_SHIFT) != 0);
        io.AddKeyEvent(ImGuiMod_Alt, (mods & GLFW_MOD_ALT) != 0);

        const ImGuiKey ikey = glfw_key_to_imgui(key);
        if (ikey != ImGuiKey_None) {
            io.AddKeyEvent(ikey, action == GLFW_PRESS);
        }
    }

    void Window::Impl::on_char(GLFWwindow *win, unsigned int codepoint) {
        (void)win;
        if (ImGui::GetCurrentContext()) {
            ImGui::GetIO().AddInputCharacter(codepoint);
        }
    }

    Window::Impl::Impl(const WindowDesc &init_desc) : desc(init_desc) {
        ensure_glfw_init();

        if (desc.backend == Backend::Vulkan) {
            glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
        } else {
            glfwWindowHint(GLFW_CLIENT_API, GLFW_OPENGL_API);
            glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
            glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
            glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
        }

        handle = glfwCreateWindow(desc.width, desc.height, desc.title.c_str(), nullptr, nullptr);
        if (!handle) {
            release_glfw();
            throw std::runtime_error("Failed to create GLFW window");
        }

        glfwSetWindowUserPointer(handle, this);
        glfwSetScrollCallback(handle, &Impl::on_scroll);
        glfwSetMouseButtonCallback(handle, &Impl::on_mouse_button);
        glfwSetCursorPosCallback(handle, &Impl::on_cursor_pos);
        glfwSetKeyCallback(handle, &Impl::on_key);
        glfwSetCharCallback(handle, &Impl::on_char);

        if (desc.backend == Backend::OpenGL) {
            glfwMakeContextCurrent(handle);
        }

        glfwGetFramebufferSize(handle, &fb_width, &fb_height);

        Diligent::LinuxNativeWindow native_win;
        native_win.WindowId = static_cast<Diligent::Uint32>(glfwGetX11Window(handle));
        native_win.pDisplay = glfwGetX11Display();

        Diligent::SwapChainDesc sc_desc;
        sc_desc.Width = fb_width > 0 ? static_cast<Diligent::Uint32>(fb_width) : 1u;
        sc_desc.Height = fb_height > 0 ? static_cast<Diligent::Uint32>(fb_height) : 1u;

        if (desc.backend == Backend::Vulkan) {
            auto *factory_vk = Diligent::GetEngineFactoryVk();
            if (!factory_vk) {
                destroy();
                throw std::runtime_error("Failed to get Diligent Vulkan engine factory");
            }
            factory_vk->SetMessageCallback(&diligent_log_callback);

            Diligent::EngineVkCreateInfo engine_ci;
            engine_ci.EnableValidation = desc.validation;

            factory_vk->CreateDeviceAndContextsVk(engine_ci, &device, &context);
            if (!device || !context) {
                destroy();
                throw std::runtime_error("Failed to create Diligent Vulkan device/context");
            }

            factory_vk->CreateSwapChainVk(device, context, sc_desc, native_win, &swap_chain);
        } else {
            auto *factory_gl = Diligent::GetEngineFactoryOpenGL();
            if (!factory_gl) {
                destroy();
                throw std::runtime_error("Failed to get Diligent OpenGL engine factory");
            }
            factory_gl->SetMessageCallback(&diligent_log_callback);

            Diligent::EngineGLCreateInfo engine_ci;
            engine_ci.Window = native_win;
            engine_ci.Features.SeparablePrograms = Diligent::DEVICE_FEATURE_STATE_OPTIONAL;

            factory_gl->CreateDeviceAndSwapChainGL(engine_ci, &device, &context, sc_desc, &swap_chain);
        }

        if (!swap_chain) {
            destroy();
            throw std::runtime_error("Failed to create Diligent swap chain");
        }

        const auto &final_sc = swap_chain->GetDesc();
        Diligent::ImGuiDiligentCreateInfo imgui_ci;
        imgui_ci.pDevice = device;
        imgui_ci.BackBufferFmt = final_sc.ColorBufferFormat;
        imgui_ci.DepthBufferFmt = final_sc.DepthBufferFormat;
        imgui = std::make_unique<Diligent::ImGuiImplDiligent>(imgui_ci);

        const float scale = desc.ui_scale > 0.0f ? desc.ui_scale : 1.0f;
        ImGui::StyleColorsDark();
        ImGui::GetStyle().ScaleAllSizes(scale);
        ImGui::GetIO().FontGlobalScale = scale;

        last_time = glfwGetTime();
    }

    Window::Impl::~Impl() { destroy(); }

    void Window::Impl::destroy() {
        if (context) {
            context->Flush();
        }
        imgui.reset();
        swap_chain.Release();
        context.Release();
        device.Release();

        if (handle) {
            glfwDestroyWindow(handle);
            handle = nullptr;
            release_glfw();
        }
    }

    Window::Window(const WindowDesc &desc) : m_impl(std::make_unique<Impl>(desc)) {}

    Window::~Window() = default;
    Window::Window(Window &&) noexcept = default;
    Window &Window::operator=(Window &&) noexcept = default;

    bool Window::poll_events() {
        m_impl->prev_keys = m_impl->cur_keys;
        m_impl->prev_mouse = m_impl->cur_mouse;
        m_impl->scroll_accum = 0.0f;
        glfwPollEvents();
        m_impl->scroll_delta = m_impl->scroll_accum;

        for (std::size_t i = 0; i < m_impl->cur_mouse.size(); ++i) {
            m_impl->cur_mouse[i] = (glfwGetMouseButton(m_impl->handle, static_cast<int>(i)) == GLFW_PRESS);
        }

        for (std::size_t i = 0; i < static_cast<std::size_t>(Key::Count); ++i) {
            const int gk = to_glfw_key(static_cast<Key>(i));
            m_impl->cur_keys[i] = (gk != GLFW_KEY_UNKNOWN) && (glfwGetKey(m_impl->handle, gk) == GLFW_PRESS);
        }

        const double now = glfwGetTime();
        const float raw_dt = static_cast<float>(now - m_impl->last_time);
        m_impl->last_time = now;
        m_impl->dt = (raw_dt > 0.0f && raw_dt < 0.25f) ? raw_dt : (1.0f / 60.0f);

        double mx = 0.0;
        double my = 0.0;
        glfwGetCursorPos(m_impl->handle, &mx, &my);
        const Vec2 cur{static_cast<float>(mx), static_cast<float>(my)};

        if (m_impl->first_mouse) {
            m_impl->mouse_delta = {0.0f, 0.0f};
            m_impl->first_mouse = false;
        } else {
            m_impl->mouse_delta = {cur.x - m_impl->mouse_pos.x, cur.y - m_impl->mouse_pos.y};
        }
        m_impl->mouse_pos = cur;

        return glfwWindowShouldClose(m_impl->handle) == 0;
    }

    void Window::begin_frame(const Color &clear_color) {
        int cur_w = 0;
        int cur_h = 0;
        glfwGetFramebufferSize(m_impl->handle, &cur_w, &cur_h);

        if (cur_w <= 0 || cur_h <= 0) {
            m_impl->frame_active = false;
            return;
        }

        if (cur_w != m_impl->fb_width || cur_h != m_impl->fb_height) {
            m_impl->fb_width = cur_w;
            m_impl->fb_height = cur_h;
            m_impl->swap_chain->Resize(static_cast<Diligent::Uint32>(cur_w), static_cast<Diligent::Uint32>(cur_h));
        }

        auto *rtv = m_impl->swap_chain->GetCurrentBackBufferRTV();
        auto *dsv = m_impl->swap_chain->GetDepthBufferDSV();

        m_impl->context->SetRenderTargets(1, &rtv, dsv, Diligent::RESOURCE_STATE_TRANSITION_MODE_TRANSITION);

        const float rgba[4] = {clear_color.r, clear_color.g, clear_color.b, clear_color.a};
        m_impl->context->ClearRenderTarget(rtv, rgba, Diligent::RESOURCE_STATE_TRANSITION_MODE_TRANSITION);

        if (dsv) {
            m_impl->context->ClearDepthStencil(dsv, Diligent::CLEAR_DEPTH_FLAG, 1.0f, 0, Diligent::RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
        }

        int win_w = 0;
        int win_h = 0;
        glfwGetWindowSize(m_impl->handle, &win_w, &win_h);

        if (ImGui::GetCurrentContext()) {
            ImGuiIO &io = ImGui::GetIO();
            io.DeltaTime = m_impl->dt;
            io.DisplaySize = ImVec2(static_cast<float>(win_w), static_cast<float>(win_h));
            if (win_w > 0 && win_h > 0) {
                io.DisplayFramebufferScale = ImVec2(static_cast<float>(cur_w) / static_cast<float>(win_w), static_cast<float>(cur_h) / static_cast<float>(win_h));
            }
        }

        m_impl->imgui->NewFrame(static_cast<Diligent::Uint32>(cur_w), static_cast<Diligent::Uint32>(cur_h), Diligent::SURFACE_TRANSFORM_IDENTITY);

        m_impl->frame_active = true;
    }

    void Window::end_frame() {
        if (!m_impl->frame_active) {
            return;
        }

        m_impl->imgui->Render(m_impl->context);
        m_impl->swap_chain->Present(m_impl->desc.vsync ? 1u : 0u);
        m_impl->frame_active = false;
    }

    int Window::width() const { return m_impl->fb_width; }
    int Window::height() const { return m_impl->fb_height; }

    float Window::aspect() const {
        if (m_impl->fb_height <= 0) {
            return 1.0f;
        }
        return static_cast<float>(m_impl->fb_width) / static_cast<float>(m_impl->fb_height);
    }

    float Window::dt() const { return m_impl->dt; }
    bool Window::frame_active() const { return m_impl->frame_active; }

    Vec2 Window::mouse_pos() const { return m_impl->mouse_pos; }
    Vec2 Window::mouse_delta() const { return m_impl->mouse_delta; }
    float Window::scroll_delta() const { return m_impl->scroll_delta; }

    bool Window::mouse_down(MouseButton button) const {
        const auto idx = static_cast<std::size_t>(button);
        if (idx >= m_impl->cur_mouse.size()) {
            return false;
        }
        return m_impl->cur_mouse[idx];
    }

    bool Window::mouse_pressed(MouseButton button) const {
        const auto idx = static_cast<std::size_t>(button);
        if (idx >= m_impl->cur_mouse.size()) {
            return false;
        }
        return m_impl->cur_mouse[idx] && !m_impl->prev_mouse[idx];
    }

    bool Window::key_down(Key key) const {
        const auto idx = static_cast<std::size_t>(key);
        if (idx >= static_cast<std::size_t>(Key::Count)) {
            return false;
        }
        return m_impl->cur_keys[idx];
    }

    bool Window::key_pressed(Key key) const {
        const auto idx = static_cast<std::size_t>(key);
        if (idx >= static_cast<std::size_t>(Key::Count)) {
            return false;
        }
        return m_impl->cur_keys[idx] && !m_impl->prev_keys[idx];
    }

} // namespace viz
