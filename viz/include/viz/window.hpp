#pragma once

#include "viz/types.hpp"

#include <memory>
#include <string>

namespace viz {

    class Renderer;

    struct WindowDesc {
        std::string title = "Viz";
        int width = 1280;
        int height = 720;
        Backend backend = Backend::Vulkan;
        bool vsync = true;
        float ui_scale = 2.0f;
#ifndef NDEBUG
        bool validation = true;
#else
        bool validation = false;
#endif
    };

    class Window {
    public:
        explicit Window(const WindowDesc &desc = {});
        ~Window();

        Window(const Window &) = delete;
        Window &operator=(const Window &) = delete;
        Window(Window &&) noexcept;
        Window &operator=(Window &&) noexcept;

        bool poll_events();
        void begin_frame(const Color &clear_color = {0.09f, 0.10f, 0.13f, 1.0f});
        void end_frame();

        int width() const;
        int height() const;
        float aspect() const;
        float dt() const;
        bool frame_active() const;

        Vec2 mouse_pos() const;
        Vec2 mouse_delta() const;
        float scroll_delta() const;
        bool mouse_down(MouseButton button) const;
        bool mouse_pressed(MouseButton button) const;

        bool key_down(Key key) const;
        bool key_pressed(Key key) const;

    private:
        friend class Renderer;
        struct Impl;
        std::unique_ptr<Impl> m_impl;
    };

} // namespace viz
