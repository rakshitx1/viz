# Viz API Reference (`Viz::Viz` & `Viz::Smt`)

> **Zero dependency leakage:** Consuming projects only include viz. Diligent Engine, GLFW, and Z3 symbols remain private inside the library binaries.

| CMake Target | Umbrella Header | Individual Headers | Direct Link (Shared) | Purpose |
|---|---|---|---|---|
| `Viz::Viz` | `<viz/viz.hpp>` | `app.hpp`, `camera.hpp`, `renderer.hpp`, `types.hpp`, `ui.hpp`, `window.hpp` | `-lViz` | 2D/3D rendering, windowing, ImGui UI, async capture |
| `Viz::Smt` | `<viz/smt.hpp>` | `smt.hpp` | `-lVizSmt` | Z3 SMT/SAT solver + math/English DSL (no graphics deps) |
| `Viz::All` | Both | All of the above | `-lViz -lVizSmt` | Combined visualization + constraint solving |

```cmake
find_package(Viz REQUIRED COMPONENTS Viz Smt All)
target_link_libraries(my_app PRIVATE Viz::All)
```

---

# Part 1: `Viz::Viz` (`namespace viz`)

## How `Viz::Viz` Works

### Frame & Capture Lifecycle (`App::step()`)

![Viz App::step Frame & Capture Lifecycle](viz-app-lifecycle.svg)

### Batching, Mode Switching & Alpha Sorting

`Renderer` batches geometry on the CPU and flushes whenever `set_camera(...)` / `set_2d(...)` is called or the frame ends, so **3D worlds and 2D HUDs compose cleanly in the same frame**:

![Viz 2D/3D Render Batching & Capture Timing Pipeline](viz-render-pipeline.svg)

---

## `Viz::Viz` Task Cheat Sheet

| I want to... | Call | Key Notes |
|---|---|---|
| **Run headless (no display server)** | `AppDesc{}.with_headless(true)` | Vulkan renders offscreen without X11/Wayland; read pixels via `window.readback_framebuffer()`. |
| **Mix 3D world + 2D overlay in 1 frame** | `app.set_2d(false); /* 3D */ app.set_2d(true); /* 2D */` | `set_2d()` flushes the 3D pass immediately before switching to 2D ortho. |
| **Draw thick 2D lines on Vulkan & OpenGL** | `draw.line_2d(a, b, col, 0.05f)` | `thickness <= 0` uses 1px hardware lines; `thickness > 0` expands to world-space quads (miter/bevel joins on `polyline_2d`). |
| **Plot a large/animated 2D scalar grid** | `draw.imshow_2d(vals, cols, rows, min, max, cmap)` | Uploads to a pooled GPU `Texture` (1 quad). Use `heatmap_2d` only for small grids (`<= 64x64`), as it emits 2 tris per cell. |
| **Render translucent 3D objects** | `draw.sphere_3d(p, r, Color::cyan().with_alpha(0.4f))` | Any 3D primitive with `a < 0.999f` is automatically depth-sorted back-to-front with depth writes off. |
| **Pick 2D/3D objects with the mouse** | `app.mouse_world_2d()` / `app.mouse_ray_3d()` | Check `!viz::ui::want_capture_mouse()` first; `Ray3` has `.intersect_plane/y_plane/box/sphere`. |
| **Drag/paint without orbiting camera** | `app.set_auto_camera(false)` | Re-enable on mouse release so default orbit/pan resumes. |
| **Record smooth animation regardless of FPS** | `app.start_recording("out.mp4")` | Default `VideoDesc::fixed_dt = true` locks `app.dt()` to `1.0f / fps`. Requires `ffmpeg` in `PATH`. |
| **Save a screenshot with zero external tools** | `app.save_screenshot("shot.png")` | `.png`, `.bmp`, `.ppm` use inbuilt lossless writers; `.jpg`/`.webp` use `ffmpeg`. Empty `""` auto-names `<exe>_<timestamp>.png`. |

---

## 1. Core Types & Math (`<viz/types.hpp>`)

```cpp
enum class Backend        { Vulkan, OpenGL };
enum class WindowPlatform { Auto, Wayland, X11 }; // OpenGL requires X11
enum class GpuPreference  { Auto, Discrete, Integrated, Software }; // Auto: Discrete -> Integrated -> Software
enum class MouseButton    { Left = 0, Right = 1, Middle = 2 };
enum class Colormap       { Classic, Viridis, Plasma, Magma, Turbo, Grayscale };

enum class Key {
    A, B, C, D, E, F, G, H, I, J, K, L, M,
    N, O, P, Q, R, S, T, U, V, W, X, Y, Z,
    Num0, Num1, Num2, Num3, Num4, Num5, Num6, Num7, Num8, Num9,
    Space, Enter, Escape, Tab, Backspace, Delete,
    Left, Right, Up, Down,
    LeftShift, RightShift, LeftControl, RightControl, LeftAlt, RightAlt,
    F1, F2, F3, F4, F5, F6, F7, F8, F9, F10, F11, F12,
    Count
};

struct Color {
    float r = 0.0f, g = 0.0f, b = 0.0f, a = 1.0f;

    Color with_alpha(float alpha) const;
    static Color white();  static Color black();  static Color red();
    static Color green();  static Color blue();   static Color yellow();
    static Color cyan();   static Color orange(); static Color gray(float v = 0.5f);
};

Color colormap_sample(Colormap map, float t); // t is clamped to [0, 1]

struct Vec2 { float x = 0.0f, y = 0.0f; };
struct Vec3 { float x = 0.0f, y = 0.0f, z = 0.0f; };

struct Ray3 {
    Vec3 origin = {0.0f, 0.0f, 0.0f};
    Vec3 dir    = {0.0f, 0.0f, -1.0f};

    // All intersection helpers ignore hits behind origin (t < 0).
    bool intersect_plane(Vec3 plane_point, Vec3 plane_normal, Vec3& out_hit) const;
    bool intersect_y_plane(float y, Vec3& out_hit) const;
    bool intersect_box(Vec3 min_pt, Vec3 max_pt, float& out_t) const;
    bool intersect_sphere(Vec3 center, float radius, float& out_t) const;
};
```

---

## 2. Application Runner (`<viz/app.hpp>`)

### `AppDesc`

| Field | Type | Default | Fluent Setter |
|---|---|---|---|
| `title` | `std::string` | `"Viz"` | `with_title(std::string)` |
| `width`, `height` | `int` | `1280`, `720` | `with_size(int w, int h)` |
| `backend` | `Backend` | `Backend::Vulkan` | `with_backend(Backend)` |
| `window_platform` | `WindowPlatform` | `WindowPlatform::Auto` | `with_window_platform(WindowPlatform)` |
| `gpu` | `GpuPreference` | `GpuPreference::Auto` | `with_gpu(GpuPreference)` |
| `gpu_index` | `int` | `-1` (`>= 0` picks exact Vulkan adapter) | `with_gpu_index(int)` |
| `vsync` | `bool` | `true` | `with_vsync(bool)` |
| `msaa_samples` | `int` | `4` (`<= 1` disables; clamps to max supported) | `with_msaa(int)` |
| `fullscreen` | `bool` | `false` | `with_fullscreen(bool)` |
| `headless` | `bool` | `false` | `with_headless(bool)` |
| `ui_scale` | `float` | `0.0f` (`<= 0` auto-scales from OS DPI + size) | `with_ui_scale(float)` |
| `bg_color` | `Color` | `{0.09f, 0.10f, 0.13f, 1.0f}` | `with_bg(Color)` |
| `show_capture_ui` | `bool` | `true` (forced `false` when `headless = true`) | `with_capture_ui(bool)` |
| `capture_include_ui` | `bool` | `true` | `with_capture_include_ui(bool)` |
| `screenshot_key` | `Key` | `Key::F12` (`Key::Count` disables hotkey) | `with_screenshot_key(Key)` |
| `record_key` | `Key` | `Key::F9` (`Key::Count` disables hotkey) | `with_record_key(Key)` |

### `App`

```cpp
class App {
public:
    Renderer& draw; // public alias to renderer()

    App();
    explicit App(const AppDesc& desc);
    explicit App(std::string title, int width = 1280, int height = 720);
    ~App(); // flushes final frame, stops recording, waits for pending saves

    bool step();                    // false when window closed
    void set_2d(bool enabled = true);
    bool is_2d() const;
    void set_auto_camera(bool enabled);
    void reset_camera();            // resets both Camera2D and Camera3D to defaults

    // Capture (empty path auto-names "<exe>_<YYYY-MM-DD_HH-MM-SS>.png/.mp4")
    std::string save_screenshot(const std::string& path = "");
    std::string save_screenshot(const std::string& path, bool include_ui);
    bool start_recording(const std::string& path = "", const VideoDesc& desc = {});
    void stop_recording();
    bool is_recording() const;
    void set_show_capture_ui(bool enabled);
    bool show_capture_ui() const;
    void draw_capture_controls();   // draws Shot/Rec buttons inside current ImGui window

    // Picking & accessors
    Vec2 mouse_world_2d() const;
    Ray3 mouse_ray_3d() const;
    float dt() const;               // locked to 1/fps when recording with fixed_dt = true
    float elapsed() const;
    Window& window();
    Renderer& renderer();
    Camera2D& camera_2d();
    Camera3D& camera_3d();
};
```

---

## 3. Window & Capture (`<viz/window.hpp>`)

### `WindowDesc` & `VideoDesc`

| Struct | Field | Type | Default | Notes |
|---|---|---|---|---|
| `WindowDesc` | `title` | `std::string` | `"Viz"` | Appends `[Saving...]` while async saves are in flight |
| `WindowDesc` | `width`, `height` | `int` | `1280`, `720` | Initial client/offscreen dimensions |
| `WindowDesc` | `backend` | `Backend` | `Backend::Vulkan` | Displayless `headless = true` requires `Backend::Vulkan` |
| `WindowDesc` | `window_platform` | `WindowPlatform` | `WindowPlatform::Auto` | `Auto` selects X11 for OpenGL, Wayland/X11 for Vulkan |
| `WindowDesc` | `gpu`, `gpu_index` | `GpuPreference`, `int` | `Auto`, `-1` | Vulkan adapter preference or explicit index |
| `WindowDesc` | `vsync` | `bool` | `true` | Ignored in offscreen headless mode |
| `WindowDesc` | `msaa_samples` | `int` | `4` | Resolved before UI & capture |
| `WindowDesc` | `fullscreen`, `headless` | `bool`, `bool` | `false`, `false` | Offscreen rendering without a visible window |
| `WindowDesc` | `ui_scale` | `float` | `0.0f` | `<= 0` auto-detects from DPI + window height |
| `WindowDesc` | `validation` | `bool` | `true` (Debug) / `false` (Release) | Enables backend validation layers |
| `VideoDesc` | `fps` | `int` | `60` | Target video frame rate |
| `VideoDesc` | `include_ui` | `bool` | `true` | Capture ImGui windows or only the 2D/3D scene |
| `VideoDesc` | `fixed_dt` | `bool` | `true` | Locks `dt()` to `1.0f / fps` for smooth offline/slow renders |
| `VideoDesc` | `crf` | `int` | `18` | Quality factor for `.mp4` (H.264) / `.webm` (VP9) |

### `Window`

```cpp
class Window {
public:
    explicit Window(const WindowDesc& desc = {});

    bool poll_events();
    void begin_frame(const Color& clear_color = {0.09f, 0.10f, 0.13f, 1.0f});
    void end_frame();
    bool frame_active() const; // false if minimized / zero-sized; skip draw calls when false

    // Async capture & synchronous readback
    std::string save_screenshot(const std::string& path = "", bool include_ui = true);
    bool start_recording(const std::string& path = "", const VideoDesc& desc = {});
    void stop_recording();
    bool is_recording() const;
    double recording_elapsed() const;
    const std::string& recording_path() const;
    int active_saves() const;
    std::string poll_capture_status();
    std::vector<std::uint8_t> readback_framebuffer(); // top-to-bottom RGBA8 (w * h * 4 bytes)

    // Viewport & input (down = true every frame held; pressed = true only on rising edge)
    int width() const;  int height() const;  float aspect() const;  float dt() const;
    Vec2 mouse_pos() const;  Vec2 mouse_delta() const;  float scroll_delta() const;
    bool mouse_down(MouseButton button) const;
    bool mouse_pressed(MouseButton button) const;
    bool key_down(Key key) const;
    bool key_pressed(Key key) const;
};
```

---

## 4. Cameras (`<viz/camera.hpp>`)

| Type | Fields & Defaults | Mouse Controls (`handle_input`) | Picking |
|---|---|---|---|
| `Camera2D` | `Vec2 center = {0,0}; float view_height = 10.0f;` | Left/Right drag pans; Scroll zooms (`view_height` clamped `[0.01, 10000]`) | `screen_to_world(pos, w, h)` |
| `Camera3D` | `Vec3 target = {0,0,0}; float distance = 12.0f; float yaw = 0.65f; float pitch = 0.45f; float fov_deg = 45.0f; float near_z = 0.05f; float far_z = 500.0f;` | Left drag orbits (`pitch` clamped `[-1.55, 1.55]`); Right/Middle drag pans; Scroll zooms (`distance` clamped `[0.1, 1000]`) | `screen_to_ray(pos, w, h)` |

---

## 5. Renderer & Textures (`<viz/renderer.hpp>`)

### `Texture` & `PlotAxesDesc`

```cpp
enum class TextureFilter { Linear, Nearest };

class Texture {
public:
    Texture(); // invalid until constructed with pixel data
    Texture(Window& window, int width, int height, const std::uint8_t* rgba_pixels,
            TextureFilter filter = TextureFilter::Linear);

    void update(const std::uint8_t* rgba_pixels); // in-place GPU upload (width * height * 4 bytes)
    int width() const;  int height() const;  TextureFilter filter() const;  bool valid() const;
};

struct PlotAxesDesc {
    std::string title, x_label, y_label;
    int x_ticks = 6, y_ticks = 6;
    bool show_grid = true;
    Color axis_color = Color::gray(0.65f);
    Color grid_color = {0.22f, 0.24f, 0.29f, 0.7f};
    Color text_color = Color::white();
};
```

### `Renderer` — 2D Methods (XY plane, `z = 0`)

```cpp
// --- Lines & Polylines ---
// thickness <= 0 uses 1px hardware lines; thickness > 0 builds world-space quads (miter/bevel joins)
void line_2d(Vec2 a, Vec2 b, const Color& color = Color::white(), float thickness = 0.0f);
void polyline_2d(const std::vector<Vec2>& pts, const Color& color = Color::white(),
                 float thickness = 0.0f, bool closed = false);
void arrow_2d(Vec2 a, Vec2 b, const Color& color = Color::white(),
              float thickness = 0.0f, float head_size = 0.25f); // head clamped <= 45% of length

// --- Shapes ---
// rect_2d takes axis-aligned [min, max] corners; box_2d takes center + size + rotation angle
void rect_2d(Vec2 min_pt, Vec2 max_pt, const Color& color, bool filled = false);
void box_2d(Vec2 center, Vec2 size, float angle_rad = 0.0f,
            const Color& color = Color::white(), bool filled = false);
void circle_2d(Vec2 center, float radius, const Color& color, bool filled = false, int segments = 32);
void point_2d(Vec2 p, const Color& color = Color::white(), float radius = 0.08f); // 12-seg filled circle
void points_2d(const std::vector<Vec2>& pts, const Color& color = Color::white(), float radius = 0.08f);

// --- Plots, Parametric Curves & Splines ---
// plot_2d evaluates y = f(x) uniformly over [x_min, x_max]; curve_2d evaluates Vec2 f(t)
void plot_2d(const std::vector<float>& ys, float x_min, float x_max,
             const Color& color = Color::cyan(), float thickness = 0.0f);
template <typename Func>
void plot_2d(Func&& fn, float x_min, float x_max, int samples = 160,
             const Color& color = Color::cyan(), float thickness = 0.0f);
template <typename Func>
void curve_2d(Func&& fn, float t_min = 0.0f, float t_max = 1.0f, int samples = 64,
              const Color& color = Color::white(), float thickness = 0.0f, bool closed = false);

void quadratic_bezier_2d(Vec2 p0, Vec2 p1, Vec2 p2, const Color& color = Color::white(),
                         float thickness = 0.0f, int segments = 32);
void cubic_bezier_2d(Vec2 p0, Vec2 p1, Vec2 p2, Vec2 p3, const Color& color = Color::white(),
                     float thickness = 0.0f, int segments = 48);
void catmull_rom_2d(const std::vector<Vec2>& control_points, const Color& color = Color::white(),
                    float thickness = 0.0f, int segments_per_span = 24, bool closed = false);

// --- Textures, Images & Grids ---
// image_2d draws a user-managed Texture; imshow_2d manages a pooled GPU Texture automatically (1 quad).
void image_2d(const Texture& tex, Vec2 min_pt, Vec2 max_pt, const Color& tint = Color::white());
void image_2d(const Texture& tex, Vec2 center, Vec2 size, float angle_rad, const Color& tint = Color::white());
void imshow_2d(const std::uint8_t* rgba_pixels, int width, int height, Vec2 min_pt, Vec2 max_pt,
               TextureFilter filter = TextureFilter::Nearest); // top-to-bottom RGBA8
void imshow_2d(const std::vector<float>& values, int cols, int rows, Vec2 min_pt, Vec2 max_pt,
               Colormap cmap = Colormap::Viridis, float v_min = 0.0f, float v_max = 0.0f,
               TextureFilter filter = TextureFilter::Linear);  // row 0 at min_pt.y; auto-ranges if v_min >= v_max

// heatmap_2d & cells_2d emit 2 triangles per cell into the vertex batch (prefer imshow_2d for large grids).
void heatmap_2d(const std::vector<float>& values, int cols, int rows, Vec2 min_pt, Vec2 max_pt,
                float v_min = 0.0f, float v_max = 0.0f, Colormap cmap = Colormap::Classic);
void cells_2d(const std::vector<Color>& cells, int cols, int rows, Vec2 min_pt, Vec2 max_pt);

// --- Plot Chrome, Fields & Helpers ---
void plot_axes_2d(Vec2 min_pt, Vec2 max_pt, const PlotAxesDesc& desc = {}); // nice-number ticks
void colorbar_2d(Vec2 min_pt, Vec2 max_pt, Colormap cmap = Colormap::Viridis,
                 float v_min = 0.0f, float v_max = 1.0f, std::string_view label = "", int ticks = 5);
template <typename Func>
void vector_field_2d(Func&& fn, Vec2 min_pt, Vec2 max_pt, int nx = 14, int ny = 14,
                     float arrow_scale = 0.35f, const Color& color = Color::cyan());
void grid_2d(float half_extent = 10.0f, float step = 1.0f, const Color& color = {0.22f, 0.24f, 0.29f, 1.0f});
void axes_2d(float length = 5.0f);
void label_2d(Vec2 pos, std::string_view text, const Color& color = Color::white());
```

### `Renderer` — 3D Methods (`+Y` up, right-handed)

```cpp
// --- Lines & Points ---
void line_3d(Vec3 a, Vec3 b, const Color& color = Color::white());
void polyline_3d(const std::vector<Vec3>& pts, const Color& color = Color::white(), bool closed = false);
void arrow_3d(Vec3 a, Vec3 b, const Color& color = Color::white(), float head_length = 0.25f);

// point_3d is an 8-tri lit octahedron (fast for thousands of points); sphere_3d is a smooth UV sphere.
void point_3d(Vec3 p, const Color& color = Color::white(), float radius = 0.08f);
void points_3d(const std::vector<Vec3>& pts, const Color& color = Color::white(), float radius = 0.08f);
void sphere_3d(Vec3 center, float radius, const Color& color, bool filled = true, int slices = 20, int stacks = 14);

// --- Solids & Meshes ---
void triangle_3d(Vec3 a, Vec3 b, Vec3 c, const Color& color, bool lit = false);
void box_3d(Vec3 center, Vec3 size, const Color& color, bool filled = false, bool lit = true);
void box_3d(Vec3 center, Vec3 size, Vec3 euler_rad, const Color& color, bool filled = false, bool lit = true);
void cylinder_3d(Vec3 a, Vec3 b, float radius, const Color& color, bool filled = true, int segments = 20);
// Uses per-vertex normals when normals.size() == positions.size(); otherwise computes flat face normals.
void mesh_3d(const std::vector<Vec3>& positions, const std::vector<Vec3>& normals,
             const std::vector<std::uint32_t>& indices, const Color& color);

// --- Curves, Surfaces & Fields ---
template <typename Func>
void curve_3d(Func&& fn, float t_min = 0.0f, float t_max = 1.0f, int samples = 96,
              const Color& color = Color::white(), bool closed = false);
void quadratic_bezier_3d(Vec3 p0, Vec3 p1, Vec3 p2, const Color& color = Color::white(), int segments = 32);
void cubic_bezier_3d(Vec3 p0, Vec3 p1, Vec3 p2, Vec3 p3, const Color& color = Color::white(), int segments = 48);
void catmull_rom_3d(const std::vector<Vec3>& control_points, const Color& color = Color::white(),
                    int segments_per_span = 24, bool closed = false);

// Heightfield y = f(x, z), row-major [iz * nx + ix], with central-difference normals + colormap.
void surface_3d(const std::vector<float>& ys, int nx, int nz, float x_min, float x_max,
                float z_min, float z_max, bool wireframe = false, Colormap cmap = Colormap::Classic);
template <typename Func>
void surface_3d(Func&& fn, float x_min, float x_max, float z_min, float z_max, int nx = 48, int nz = 48,
                bool wireframe = false, Colormap cmap = Colormap::Classic);
template <typename Func>
void vector_field_3d(Func&& fn, Vec3 min_pt, Vec3 max_pt, int nx = 6, int ny = 4, int nz = 6,
                     float arrow_scale = 0.35f, const Color& color = Color::cyan());

// --- Helpers & Batch Control ---
void grid_3d(float half_extent = 10.0f, float step = 1.0f, const Color& color = {0.22f, 0.24f, 0.29f, 1.0f});
void axes_3d(float length = 2.0f);
void label_3d(Vec3 pos, std::string_view text, const Color& color = Color::white());
void set_camera(const Camera3D& cam); // flushes queued geometry before switching
void set_camera(const Camera2D& cam); // flushes queued geometry before switching
void flush();
```

---

## 6. Immediate-Mode UI (`<viz/ui.hpp>`, `namespace viz::ui`)

```cpp
// Windows (always pair begin/begin_overlay* with end())
bool begin(const char* title, bool auto_resize = false);
bool begin_overlay(const char* id, Vec2 pos); // pinned, titleless, auto-resized, no .ini save
bool begin_overlay_top_right(const char* id, Vec2 margin = {12.0f, 12.0f});
void end();
void set_next_window_pos(Vec2 pos, bool first_use_only = false); // true lets users drag it afterwards

// Layout & widgets
void same_line();
void separator();
void text(const char* fmt, ...);
void text_colored(const Color& color, const char* fmt, ...);
bool button(const char* label);
bool toggle_button(const char* label, bool active); // highlights red when active == true
bool checkbox(const char* label, bool* value);
bool slider_float(const char* label, float* value, float min_val, float max_val);
bool slider_int(const char* label, int* value, int min_val, int max_val);
bool color_edit(const char* label, Color* color);

// Legend & input guards (check want_capture_* before handling scene clicks/keys)
struct LegendEntry { std::string label; Color color; };
void legend(const char* id, Vec2 pos, const std::vector<LegendEntry>& entries);
void set_font_scale(float scale);
bool want_capture_mouse();
bool want_capture_keyboard();
```

---

## `Viz::Viz` Example: 3D Wave Surface + Ray-Picked Emitter

```cpp
#include <viz/viz.hpp>
#include <cmath>

int main() {
    viz::App app(viz::AppDesc{}.with_title("Wave & Ray Picker").with_size(1280, 720));

    viz::Vec3 emitter{1.5f, 0.0f, -1.0f};
    float freq = 2.2f;
    bool paused = false;
    bool pick_mode = false;
    float t = 0.0f;

    for (; app.step();) {
        if (!viz::ui::want_capture_keyboard()) {
            if (app.window().key_pressed(viz::Key::Space)) paused = !paused;
            if (app.window().key_pressed(viz::Key::R)) app.reset_camera();
        }
        if (!paused) t += app.dt();

        // Hold Shift (or toggle pick_mode) to drag the emitter across the y = 0 ground plane
        const bool picking = pick_mode || app.window().key_down(viz::Key::LeftShift);
        app.set_auto_camera(!picking);

        viz::Vec3 hit{};
        if (picking && !viz::ui::want_capture_mouse() &&
            app.window().mouse_down(viz::MouseButton::Left) &&
            app.mouse_ray_3d().intersect_y_plane(0.0f, hit)) {
            emitter = hit;
        }

        app.draw.grid_3d(5.0f, 1.0f);
        app.draw.surface_3d(
            [&](float x, float z) {
                const float r = std::hypot(x - emitter.x, z - emitter.z);
                return std::sin(r * freq - t * 3.0f) * std::exp(-r * 0.25f);
            },
            -4.5f, 4.5f, -4.5f, 4.5f, 56, 56, false, viz::Colormap::Viridis);

        app.draw.sphere_3d({emitter.x, 1.1f, emitter.z}, 0.22f, viz::Color::orange().with_alpha(0.7f));
        app.draw.label_3d({emitter.x, 1.45f, emitter.z}, "Emitter (Shift+Drag)", viz::Color::white());

        viz::ui::set_next_window_pos({12.0f, 12.0f}, true);
        if (viz::ui::begin("Controls", true)) {
            viz::ui::checkbox("Paused (Space)", &paused);
            viz::ui::checkbox("Move Emitter (or Shift)", &pick_mode);
            viz::ui::slider_float("Frequency", &freq, 0.5f, 5.0f);
            if (viz::ui::button("Reset Camera (R)")) app.reset_camera();
        }
        viz::ui::end();
    }
    return 0;
}
```

---
---

# Part 2: `Viz::Smt` (`namespace viz::smt`, `<viz/smt.hpp>`)

## How `Viz::Smt` Works

`Viz::Smt` wraps Z3 so **expression construction and `solve()` never throw**: sort mismatches, cross-solver expressions, or DSL syntax errors poison the `Expr` / current `push()` scope and surface cleanly as `Status::Error` + `last_error()`. C++ `Expr` variables and string DSL statements share the same symbol table (`named_vars`).

![Viz SMT Solver Architecture & Execution Pipeline](viz-smt-architecture.svg)

---

## `Viz::Smt` Task Cheat Sheet

| I want to... | Call | Key Notes |
|---|---|---|
| **Create typed C++ variables** | `s.int_var("x")`, `bool_var`, `real_var`, `bv_var("b", 8)` | Automatically registered in `named_vars` so DSL strings can reference `"x"` too. |
| **Add constraints from strings / files** | `s.add("x belongto integer; x + y > 5")` | Splits on `;` and `\n`, ignores `#` / `//` comments, supports math DSL + English templates. |
| **Parse a string into a reusable `Expr`** | `auto e = s.expr("x^2 + y^2 == 25");` | Combine with C++ operators (`e && (x > 0)`); parse errors are stored inside `e`. |
| **Control default sort of undeclared DSL vars** | `s.set_default_sort(Sort::Real)` | Defaults to `Sort::Int`. Explicit declarations (`x in Real`, `x belongto integer`) override it. |
| **Test temporary constraints cleanly** | `s.push(); s.add(...); s.solve(); s.pop();` | `pop()` rolls back both Z3 assertions and the error stack; clears cached model. |
| **Test temporary assumptions without `push`/`pop`** | `s.solve({x == 3, flag})` | Checks assumptions for a single `solve()` call without mutating the solver. |
| **Read results by `Expr` or by name** | `s.get_int(x)` or `s.get_int("x")` | Throws `std::runtime_error` if no SAT model exists or expression isn't a concrete numeral. |
| **Prevent runaway nonlinear / hard solves** | `s.set_timeout(500)` / `s.interrupt()` | Returns `Status::Unknown` on timeout or cross-thread `interrupt()`. |

---

## `Viz::Smt` API Reference

### Enumerations & `Expr` Combinators

```cpp
enum class Status { Sat, Unsat, Unknown, Error };
enum class Sort   { Bool, Int, Real };

// Operators accept (Expr, Expr) as well as int or double on either side:
//   Unary:       -a, !a
//   Arithmetic:  +, -, *, /
//   Comparisons: ==, !=, <, <=, >, >=
//   Boolean:     &&, ||

Expr implies(const Expr& a, const Expr& b);
Expr ite(const Expr& cond, const Expr& then_e, const Expr& else_e); // if-then-else expression
Expr distinct(const std::vector<Expr>& exprs);                      // pairwise !=
Expr all_of(const std::vector<Expr>& exprs);
Expr any_of(const std::vector<Expr>& exprs);
Expr at_least_one(const std::vector<Expr>& exprs);
Expr at_most_one(const std::vector<Expr>& exprs);
Expr exactly_one(const std::vector<Expr>& exprs);
Expr sum(const std::vector<Expr>& exprs);
```

### `Solver`

```cpp
class Solver {
public:
    Solver(); // movable, non-copyable

    void set_default_sort(Sort sort); // default: Sort::Int (used for undeclared DSL vars)

    // Variables & constants (variables register into the shared name table)
    Expr bool_var(const std::string& name);
    Expr int_var(const std::string& name);
    Expr real_var(const std::string& name);
    Expr bv_var(const std::string& name, unsigned bits);
    Expr bool_val(bool v);  Expr int_val(std::int64_t v);
    Expr real_val(double v);  Expr bv_val(std::uint64_t v, unsigned bits);

    bool has_var(const std::string& name) const;
    Expr var(const std::string& name) const; // returns error Expr if not declared

    // DSL & assertions (non-throwing; errors surface via solve() == Status::Error)
    Expr expr(std::string_view dsl);         // parses a single expression into Expr
    void add(const Expr& constraint);        // asserts a Bool Expr
    void add(std::string_view dsl);          // executes ';'/newline-separated DSL statements

    void push();  void pop();  void reset(); // reset() clears assertions, errors, and named_vars
    void set_timeout(unsigned ms);
    void interrupt();

    Status solve();
    Status solve(const std::vector<Expr>& assumptions);
    const std::string& last_error() const;

    // Model extraction (requires Status::Sat; throws std::runtime_error otherwise)
    bool get_bool(const Expr& e) const;          bool get_bool(const std::string& name) const;
    std::int64_t get_int(const Expr& e) const;   std::int64_t get_int(const std::string& name) const;
    double get_real(const Expr& e) const;        double get_real(const std::string& name) const;
    std::uint64_t get_bv(const Expr& e) const;   std::uint64_t get_bv(const std::string& name) const;
    std::string model_string() const;
};
```

### Supported String DSL & Controlled English

| Category | Supported Syntax | Example |
|---|---|---|
| **Declarations** | `in`, `belongto`, `belongs to`, `is a/an`, `are`, `:` (`Int`/`Integer`/`Z`, `Real`/`R`, `Bool`, `BV(N)`) | `x, y belongto integer; r in Real; mask : BV(8)` |
| **Arithmetic & Power** | `+`, `-`, `*`, `/`, `%`, `^`, implicit mul (`2x`, `3(x+1)`), unary `-`/`+`/`!`/`not` | `2x^2 + 3y == 29` |
| **Comparisons** | `==`, `=`, `!=`, `<>`, `<`, `<=`, `>`, `>=` (supports chained comparisons) | `0 <= x < y <= 10` |
| **Logic** | `&&`/`and`, `||`/`or`, `=>`/`->`/`implies`, `<=>`/`iff` | `(a && b) => (x > 0)` |
| **Functions** | `distinct`, `all_of`, `any_of`, `at_most_one`, `at_least_one`, `exactly_one`, `sum`, `ite`/`if`, `abs`, `min`, `max`, `mod`, `is_int` | `sum(a, b, c) == 15 && distinct(a, b, c)` |
| **English Templates** | `if ... then ... [else ...]`, `... is between ... and ...`, `... is positive/negative/non-negative/even/odd`, `all different ...`, `at most/least/exactly one of ...`, `equals`, `is greater/less than`, `is at least/most` | `x is between 1 and 9; x is even; if x == 4 then y is positive` |

---

## `Viz::Smt` Example: Coupled Nonlinear Equations

```cpp
#include <viz/smt.hpp>
#include <cstdio>

int main() {
    viz::smt::Solver s;

    s.add(R"(
        x, y belongto integer
        x^2 + y^2 == 25
        y == x + 1
        x > 0
    )");

    if (s.solve() == viz::smt::Status::Sat) {
        std::printf("x = %lld, y = %lld\n",
                    static_cast<long long>(s.get_int("x")),
                    static_cast<long long>(s.get_int("y")));
    }
    else {
        std::printf("No solution found.\n");
    }
    return 0;
}
```
