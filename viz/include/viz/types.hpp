#pragma once

namespace viz {

    enum class Backend { Vulkan, OpenGL };

    enum class GpuPreference {
        Auto,         // Discrete -> Integrated -> Software
        Discrete,     // Dedicated GPU (NVIDIA / AMD)
        Integrated,   // Integrated GPU (saves power, avoids PCIe PRIME display copy)
        Software      // CPU rasterizer (e.g. llvmpipe)
    };

    enum class MouseButton { Left = 0, Right = 1, Middle = 2 };

    enum class Key {
        A = 0,
        B,
        C,
        D,
        E,
        F,
        G,
        H,
        I,
        J,
        K,
        L,
        M,
        N,
        O,
        P,
        Q,
        R,
        S,
        T,
        U,
        V,
        W,
        X,
        Y,
        Z,
        Num0,
        Num1,
        Num2,
        Num3,
        Num4,
        Num5,
        Num6,
        Num7,
        Num8,
        Num9,
        Space,
        Enter,
        Escape,
        Tab,
        Backspace,
        Delete,
        Left,
        Right,
        Up,
        Down,
        LeftShift,
        RightShift,
        LeftControl,
        RightControl,
        LeftAlt,
        RightAlt,
        F1,
        F2,
        F3,
        F4,
        F5,
        F6,
        F7,
        F8,
        F9,
        F10,
        F11,
        F12,
        Count
    };

    struct Color {
        float r = 0.0f;
        float g = 0.0f;
        float b = 0.0f;
        float a = 1.0f;

        Color with_alpha(float alpha) const { return {r, g, b, alpha}; }

        static Color white() { return {1.0f, 1.0f, 1.0f, 1.0f}; }
        static Color black() { return {0.0f, 0.0f, 0.0f, 1.0f}; }
        static Color red() { return {0.95f, 0.25f, 0.25f, 1.0f}; }
        static Color green() { return {0.25f, 0.90f, 0.40f, 1.0f}; }
        static Color blue() { return {0.25f, 0.55f, 0.98f, 1.0f}; }
        static Color yellow() { return {0.98f, 0.85f, 0.25f, 1.0f}; }
        static Color cyan() { return {0.20f, 0.85f, 0.95f, 1.0f}; }
        static Color orange() { return {0.96f, 0.52f, 0.20f, 1.0f}; }
        static Color gray(float v = 0.5f) { return {v, v, v, 1.0f}; }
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

    struct Ray3 {
        Vec3 origin = {0.0f, 0.0f, 0.0f};
        Vec3 dir = {0.0f, 0.0f, -1.0f};

        bool intersect_plane(Vec3 plane_point, Vec3 plane_normal, Vec3 &out_hit) const;
        bool intersect_y_plane(float y, Vec3 &out_hit) const;
        bool intersect_box(Vec3 min_pt, Vec3 max_pt, float &out_t) const;
        bool intersect_sphere(Vec3 center, float radius, float &out_t) const;
    };

} // namespace viz
