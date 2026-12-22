# Viz

**Viz** is a lightweight, dependency-encapsulated C++17 library for **2D/3D data visualization** and **SMT constraint solving**, built on top of [Diligent Engine](https://github.com/DiligentGraphics/DiligentEngine) ([DiligentCore](https://github.com/DiligentGraphics/DiligentCore) & [DiligentTools](https://github.com/DiligentGraphics/DiligentTools)) and [Z3](https://github.com/Z3Prover/z3).

It is designed with an Arduino-like setup + single-loop philosophy: minimal boilerplate, fast compilation, self-contained public headers, and full interactive control.

> **Platform Support:** Currently targets **Linux**.

---

## Gallery

<table>
  <tr>
    <td align="center" width="50%">
      <strong>Two-Source 3D Wave Interference</strong><br>
      <code>surface_3d</code>, <code>sphere_3d</code>, <code>cylinder_3d</code>, <code>label_3d</code><br><br>
      <video src="https://github.com/user-attachments/assets/c372b6f2-e96f-4eef-a0f4-084cc50960bb" controls muted width="100%"></video>
    </td>
    <td align="center" width="50%">
      <strong>Chaotic Lorenz Attractor</strong><br>
      Twin diverging RK4 orbits (<code>dx₀ = 0.05</code>) + floor shadow<br><br>
      <video src="https://github.com/user-attachments/assets/f5ab92b3-1b73-4fa1-a05f-67cec208f538" controls muted width="100%"></video>
    </td>
  </tr>
  <tr>
    <td align="center" width="50%">
      <strong>Magnetic Torus Mesh &amp; Field Lines</strong><br>
      <code>mesh_3d</code>, <code>vector_field_3d</code>, <code>curve_3d</code>, <code>sphere_3d</code><br><br>
      <video src="https://github.com/user-attachments/assets/2852e02d-c104-44dd-b3e9-850617de5c27" controls muted width="100%"></video>
    </td>
    <td align="center" width="50%">
      <strong>3D Multi-Optimizer Gradient Descent</strong><br>
      4 momentum optimizers racing on a <code>64×64</code> loss surface<br><br>
      <video src="https://github.com/user-attachments/assets/3a2872b0-8670-4f14-90e7-7006a41ff66c" controls muted width="100%"></video>
    </td>
  </tr>
  <tr>
    <td align="center" width="50%">
      <strong>2D Double-Slit Wave Interference</strong><br>
      <code>heatmap_2d</code>, <code>cells_2d</code>, <code>rect_2d</code>, thick <code>polyline_2d</code><br><br>
      <video src="https://github.com/user-attachments/assets/7c3fc5be-fa46-4b8d-9fac-c57bc7f0d170" controls muted width="100%"></video>
    </td>
    <td align="center" width="50%">
      <strong>2D Fourier Epicycles</strong><br>
      6 rotating harmonic circles synthesizing a square wave<br><br>
      <video src="https://github.com/user-attachments/assets/8968427d-8a57-4251-8fa7-604a9e38cd3e" controls muted width="100%"></video>
    </td>
  </tr>
  <tr>
    <td align="center" width="50%">
      <strong>Z3 SMT 3D Dodecahedron 3-Coloring</strong><br>
      20-vertex, 30-edge graph solved live with <code>Viz::Smt</code><br><br>
      <video src="https://github.com/user-attachments/assets/465f68ab-b4d9-47f4-9541-e03f5b12407c" controls muted width="100%"></video>
    </td>
    <td align="center" width="50%">
      <strong>Z3 SMT 3D Balanced Box Packer</strong><br>
      Non-overlapping layout + center-of-mass &amp; obstacle constraints<br><br>
      <video src="https://github.com/user-attachments/assets/f2ee8bea-8f91-4f1c-b461-b9d93e74526b" controls muted width="100%"></video>
    </td>
  </tr>
</table>

---

## Highlights

- **Zero Header Leakage:** Diligent, GLFW, and Z3 symbols are strictly `PRIVATE`. Consuming projects only `#include <viz/...>` without pulling in heavy graphics SDK headers.
- **Single-Loop Lifecycle (`viz::App`):** No complex application classes or nested callback trees. Just starting conditions, fluent C++17 `AppDesc::with_*` configuration, and a single `for (; app.step(); )` loop.
- **Rich 2D & 3D Math Primitives:**
  - **2D:** Lines, quads, miter/bevel-joined thick polylines, circles, arrows, rotated boxes, `heatmap_2d`, `cells_2d`, GPU-textured `imshow_2d` / `viz::Texture`, `plot_axes_2d`, `colorbar_2d`, `viz::ui::legend`, vector fields, and lambda-driven function plots.
  - **3D:** Shaded/lit heightfield surfaces, cylinders, oriented 3D boxes, spheres, 3D vector fields, and indexed meshes with colormaps (`Classic`, `Viridis`, `Plasma`, `Magma`, `Turbo`, `Grayscale`).
  - **Curves & Splines:** Quadratic/Cubic Bézier curves, Catmull-Rom splines, and open/closed parametric space curves.
  - **Overlay Labels:** Screen-space text projected from 2D/3D world coordinates.
- **Built-in Async Photo & Video Capture:**
  - **Photos:** Inbuilt lossless `.png`, `.bmp`, and `.ppm` writers (zero external tools) plus `.jpg`/`.webp` via `ffmpeg`, using async GPU fence readback and a background encoder thread.
  - **Video:** Ring-buffered GPU staging capture piped to `ffmpeg` for `.mp4` (H.264), `.webm` (VP9), or `.gif` with optional fixed-timestep (`fixed_dt`) recording.
  - **Zero Boilerplate UI & Hotkeys:** Automatic `F12` screenshot, `F9` recording toggle, top-right ImGui `Shot (F12)` / `Rec (F9)` bar, live `Saving...` status, and non-blocking window close while background saves finish.
- **Headless & Multi-GPU Support:** Display-less offscreen Vulkan rendering (`headless = true`) with framebuffer readback, plus automatic discrete/integrated/software Vulkan adapter selection (`GpuPreference`).
- **Interactive Picking:** Built-in 2D screen-to-world conversion, 3D ray generation, and ray-vs-box / ray-vs-plane / ray-vs-sphere intersection queries.
- **SMT/SAT Integration (`Viz::Smt`):** First-class Z3 C++17 expression builder **and** infix math / controlled-English DSL (`s.add("x belongto integer; 0 <= x < y")`, `s.expr(...)`, named `get_int("x")`) for Boolean SAT, integer/real/bitvector arithmetic, cardinality constraints (`distinct`, `at_most_one`, `sum`), timeouts (`set_timeout`), cancellation (`interrupt()`), and non-throwing `Status::Error` reporting.
- **3-Way Modular Consumption:** Consume **just the visualizer** (`Viz::Viz`), **just the SMT solver** (`Viz::Smt`, zero graphics deps for headless servers), or **both** (`Viz::All`).

---

## Directory Structure

```text
viz/
├── cmake/                      # Package configuration templates (VizConfig.cmake.in)
├── dependencies/               # Submodules (DiligentCore, DiligentTools, Z3)
├── examples/                   # Interactive demo suite & gallery generator
│   ├── main.cpp                # Interactive demo launcher entrypoint & menu loop
│   ├── demo.hpp                # Modular demo registry
│   ├── curves.cpp              # 2D/3D parametric curves & Catmull-Rom splines
│   ├── gradient.cpp            # 3D surface optimization & 2D heatmap/gradient field
│   ├── plotting.cpp            # imshow_2d, viz::Texture, colormaps, axes & colorbar
│   ├── smt_packer.cpp          # Z3 2D/3D interactive box packer
│   ├── smt_nqueens.cpp         # Interactive N-Queens constraint solver
│   ├── wave.cpp                # 3D surface ripples & 2D vector field
│   └── gallery.cpp             # Headless PNG/MP4 gallery asset generator
├── tests/                      # SMT unit tests, golden render tests & install smoke test
├── viz/
│   ├── include/viz/            # Public, dependency-free headers
│   │   ├── app.hpp             # High-level application runner & capture hooks
│   │   ├── camera.hpp          # 2D ortho & 3D orbit cameras + ray picking
│   │   ├── renderer.hpp        # 2D/3D batch renderer & viz::Texture
│   │   ├── smt.hpp             # Z3 SMT/SAT wrapper
│   │   ├── types.hpp           # Colors, colormaps, vectors, rays, input keys
│   │   ├── ui.hpp              # Dear ImGui wrapper
│   │   ├── viz.hpp             # Umbrella header
│   │   └── window.hpp          # GLFW window, swapchain & async capture
│   └── src/                    # Implementations (Diligent/Z3 private)
└── run.sh                      # Unified build, test, and install script
```

---

## Quick Start

### Prerequisites (Ubuntu / Debian)

```bash
sudo apt update
sudo apt install -y build-essential clang ninja-build ccache mold \
                    libglfw3-dev libx11-dev libxinerama-dev libxcursor-dev \
                    libxi-dev libgl-dev libvulkan-dev vulkan-tools ffmpeg
```

*(Note: `ffmpeg` is only needed for video recording and `.jpg`/`.webp` screenshots; `.png`, `.bmp`, and `.ppm` screenshots work without it.)*

Clone with shallow submodules:

```bash
git clone --recurse-submodules --shallow-submodules https://github.com/rakshitx1/viz.git
cd viz
```

### Build & Run the Demo Playground

```bash
# Debug build and run (default)
./run.sh

# Release build and run
./run.sh r
```

### Script Usage (`./run.sh`)

```text
Usage: ./run.sh [flags...]

Build configuration:
  r             Release build (default: Debug)
  rd            RelWithDebInfo build
  mr            MinSizeRel build
  n             Use default CMake generator instead of Ninja
  s             Build shared libraries (default: static)

Build targets:
  e             Disable examples
  a             Enable and run gallery
  t             Build and run tests ONLY

Build options:
  p             Disable parallel builds
  v             Verbose build output
  c             Clean build directory
  cfg           Force CMake reconfiguration

Installation:
  i             Install Viz locally
  u             Uninstall Viz locally
                Default prefix: ~/.local

Execution:
  nr            Build/install without running applications

Logging:
  l / -log      Disable logging to build/log.txt

Other:
  h / --help    Show this help
```

### Running Tests

```bash
# Run SMT unit tests + headless Vulkan golden render tests
./run.sh t

# Verify static and shared external find_package(Viz) installs end-to-end
./tests/smoke_install.sh
```

---

## Minimal Code Example

```cpp
#include <viz/viz.hpp>
#include <cmath>

int main() {
    // 1. Starting conditions (Setup)
    viz::App app("My Visualizer");

    float t = 0.0f;

    // 2. Main loop (Runs once per frame)
    for (; app.step(); ) {
        t += app.dt();

        // 3D rendering
        app.draw.grid_3d();
        app.draw.axes_3d(2.0f);
        app.draw.sphere_3d(
            {std::cos(t) * 2.5f, 1.0f + 0.5f * std::sin(t * 2.0f), std::sin(t) * 2.5f},
            0.6f, viz::Color::orange()
        );

        // Immediate-mode UI overlay
        if (viz::ui::begin("Controls")) {
            viz::ui::text("Running at %.1f FPS", 1.0f / app.dt());
            if (viz::ui::button("Reset Camera")) {
                app.reset_camera();
            }
        }
        viz::ui::end();
    }

    return 0;
}
```

### Built-in Photo & Video Capture

Every `viz::App` comes with capture built in—no extra code required:

- **`F12` or `Shot (F12)` button:** Saves `<executable>_<YYYY-MM-DD_HH-MM-SS>.png`.
- **`F9` or `Rec (F9)` toggle:** Starts/stops recording `<executable>_<YYYY-MM-DD_HH-MM-SS>.mp4` (and automatically finalizes on exit).
- **Scripted capture:**
  ```cpp
  viz::App app("Simulation");
  app.start_recording("sim.webm"); // supports .mp4, .webm, .gif (or "" for auto-named .mp4)
  for (int frame = 0; app.step() && frame < 300; ++frame) {
      // fixed_dt = true by default so animations record smoothly at exact FPS
  }
  // ~App() renders the final frame and finishes encoding cleanly
  ```
- Customize hotkeys or hide the top-right capture bar via `viz::AppDesc` (`with_capture_ui`, `with_capture_include_ui`, `with_screenshot_key`, `with_record_key`).

---

## Using `Viz` in External Projects

Install `Viz` locally to `~/.local`:

```bash
./run.sh r i nr
```

### Mode 1: Using CMake (`find_package`)

In your project's `CMakeLists.txt`:

```cmake
# 1. Just the visualizer:
find_package(Viz REQUIRED COMPONENTS Viz)
target_link_libraries(my_viewer PRIVATE Viz::Viz)

# 2. Just the SMT solver (zero graphics deps):
find_package(Viz REQUIRED COMPONENTS Smt)
target_link_libraries(my_solver PRIVATE Viz::Smt)

# 3. Both components:
find_package(Viz REQUIRED COMPONENTS Viz Smt All)
target_link_libraries(my_app PRIVATE Viz::All) # or Viz::Viz Viz::Smt
```

### Mode 2: Direct Command Line (`clang++` / `g++`)

For shared installs (`./run.sh r s i nr`), add `~/.local` paths to your environment (e.g. in `~/.bashrc`):

```bash
export CPLUS_INCLUDE_PATH="$HOME/.local/include:${CPLUS_INCLUDE_PATH:-}"
export LIBRARY_PATH="$HOME/.local/lib:${LIBRARY_PATH:-}"
export LD_RUN_PATH="$HOME/.local/lib:${LD_RUN_PATH:-}"
```

Then compile any standalone `.cpp` file directly:

```bash
# Just SMT
clang++ -std=c++17 solve.cpp -lVizSmt -o solve && ./solve

# Just Viz
clang++ -std=c++17 render.cpp -lViz -o render && ./render

# Both
clang++ -std=c++17 full_app.cpp -lViz -lVizSmt -o full_app && ./full_app
```

*(For static installs, CMake's `find_package(Viz)` is recommended so vendored Diligent/Z3 archives and system graphics libraries are linked automatically.)*

---

## License

This project is licensed under the [MIT License](LICENSE.md).
