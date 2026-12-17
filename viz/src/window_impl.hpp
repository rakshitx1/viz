#pragma once

#include "viz/window.hpp"

#include <GLFW/glfw3.h>
#include "RefCntAutoPtr.hpp"
#include "RenderDevice.h"
#include "DeviceContext.h"
#include "SwapChain.h"

namespace viz {

struct Window::Impl {
    WindowDesc  desc;
    GLFWwindow* handle       = nullptr;
    int         fb_width     = 0;
    int         fb_height    = 0;
    bool        frame_active = false;

    Vec2  mouse_pos    = {0.0f, 0.0f};
    Vec2  mouse_delta  = {0.0f, 0.0f};
    float scroll_accum = 0.0f;
    float scroll_delta = 0.0f;
    bool  first_mouse  = true;

    Diligent::RefCntAutoPtr<Diligent::IRenderDevice>  device;
    Diligent::RefCntAutoPtr<Diligent::IDeviceContext> context;
    Diligent::RefCntAutoPtr<Diligent::ISwapChain>     swap_chain;

    explicit Impl(const WindowDesc& init_desc);
    ~Impl();
    void destroy();
    static void on_scroll(GLFWwindow* win, double xoff, double yoff);
};

} // namespace viz
