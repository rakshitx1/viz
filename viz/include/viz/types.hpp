#pragma once

namespace viz {

enum class Backend {
    Vulkan,
    OpenGL
};

enum class MouseButton {
    Left   = 0,
    Right  = 1,
    Middle = 2
};

struct Color {
    float r = 0.0f;
    float g = 0.0f;
    float b = 0.0f;
    float a = 1.0f;
};

struct Vec2 {
    float x = 0.0f;
    float y = 0.0f;
};

struct Vec3 {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
};

} // namespace viz
