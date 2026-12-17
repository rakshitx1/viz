#include "window_impl.hpp"

#if defined(VIZ_PLATFORM_LINUX)
    #define GLFW_EXPOSE_NATIVE_X11
    #include <GLFW/glfw3native.h>
#endif

#include "NativeWindow.h"
#include "EngineFactoryVk.h"
#include "EngineFactoryOpenGL.h"

#include <atomic>
#include <stdexcept>

namespace viz {

namespace {

std::atomic<int> g_window_count{0};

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

} // namespace

void Window::Impl::on_scroll(GLFWwindow *win, double /*xoff*/, double yoff) {
    auto *impl = static_cast<Impl *>(glfwGetWindowUserPointer(win));
    if (impl) {
        impl->scroll_accum += static_cast<float>(yoff);
    }
}

Window::Impl::Impl(const WindowDesc& init_desc)
    : desc(init_desc) {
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

    if (desc.backend == Backend::OpenGL) {
        glfwMakeContextCurrent(handle);
    }

    glfwGetFramebufferSize(handle, &fb_width, &fb_height);

    Diligent::LinuxNativeWindow native_win;
    native_win.WindowId = static_cast<Diligent::Uint32>(glfwGetX11Window(handle));
    native_win.pDisplay = glfwGetX11Display();

    Diligent::SwapChainDesc sc_desc;
    sc_desc.Width  = fb_width > 0 ? static_cast<Diligent::Uint32>(fb_width) : 1u;
    sc_desc.Height = fb_height > 0 ? static_cast<Diligent::Uint32>(fb_height) : 1u;

    if (desc.backend == Backend::Vulkan) {
        auto* factory_vk = Diligent::GetEngineFactoryVk();
        if (!factory_vk) {
            destroy();
            throw std::runtime_error("Failed to get Diligent Vulkan engine factory");
        }

        Diligent::EngineVkCreateInfo engine_ci;
        engine_ci.EnableValidation = desc.validation;

        factory_vk->CreateDeviceAndContextsVk(engine_ci, &device, &context);
        if (!device || !context) {
            destroy();
            throw std::runtime_error("Failed to create Diligent Vulkan device/context");
        }

        factory_vk->CreateSwapChainVk(device, context, sc_desc, native_win, &swap_chain);
    } else {
        auto* factory_gl = Diligent::GetEngineFactoryOpenGL();
        if (!factory_gl) {
            destroy();
            throw std::runtime_error("Failed to get Diligent OpenGL engine factory");
        }

        Diligent::EngineGLCreateInfo engine_ci;
        engine_ci.Window = native_win;
        engine_ci.Features.SeparablePrograms = Diligent::DEVICE_FEATURE_STATE_OPTIONAL;

        factory_gl->CreateDeviceAndSwapChainGL(engine_ci, &device, &context, sc_desc, &swap_chain);
    }

    if (!swap_chain) {
        destroy();
        throw std::runtime_error("Failed to create Diligent swap chain");
    }
}

Window::Impl::~Impl() {
    destroy();
}

void Window::Impl::destroy() {
    if (context) {
        context->Flush();
    }
    swap_chain.Release();
    context.Release();
    device.Release();

    if (handle) {
        glfwDestroyWindow(handle);
        handle = nullptr;
        release_glfw();
    }
}

Window::Window(const WindowDesc& desc)
    : m_impl(std::make_unique<Impl>(desc)) {}

Window::~Window() = default;
Window::Window(Window&&) noexcept = default;
Window& Window::operator=(Window&&) noexcept = default;

bool Window::poll_events() {
    m_impl->scroll_accum = 0.0f;
    glfwPollEvents();
    m_impl->scroll_delta = m_impl->scroll_accum;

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

void Window::begin_frame(const Color& clear_color) {
    int cur_w = 0;
    int cur_h = 0;
    glfwGetFramebufferSize(m_impl->handle, &cur_w, &cur_h);

    if (cur_w <= 0 || cur_h <= 0) {
        m_impl->frame_active = false;
        return;
    }

    if (cur_w != m_impl->fb_width || cur_h != m_impl->fb_height) {
        m_impl->fb_width  = cur_w;
        m_impl->fb_height = cur_h;
        m_impl->swap_chain->Resize(
            static_cast<Diligent::Uint32>(cur_w),
            static_cast<Diligent::Uint32>(cur_h)
        );
    }

    auto* rtv = m_impl->swap_chain->GetCurrentBackBufferRTV();
    auto* dsv = m_impl->swap_chain->GetDepthBufferDSV();

    m_impl->context->SetRenderTargets(
        1, &rtv, dsv, Diligent::RESOURCE_STATE_TRANSITION_MODE_TRANSITION
    );

    const float rgba[4] = {clear_color.r, clear_color.g, clear_color.b, clear_color.a};
    m_impl->context->ClearRenderTarget(
        rtv, rgba, Diligent::RESOURCE_STATE_TRANSITION_MODE_TRANSITION
    );

    if (dsv) {
        m_impl->context->ClearDepthStencil(
            dsv, Diligent::CLEAR_DEPTH_FLAG, 1.0f, 0,
            Diligent::RESOURCE_STATE_TRANSITION_MODE_TRANSITION
        );
    }

    m_impl->frame_active = true;
}

void Window::end_frame() {
    if (!m_impl->frame_active) {
        return;
    }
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

Vec2 Window::mouse_pos() const { return m_impl->mouse_pos; }
Vec2 Window::mouse_delta() const { return m_impl->mouse_delta; }
float Window::scroll_delta() const { return m_impl->scroll_delta; }

bool Window::mouse_down(MouseButton button) const {
    return glfwGetMouseButton(m_impl->handle, static_cast<int>(button)) == GLFW_PRESS;
}

} // namespace viz
