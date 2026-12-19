# Viz

**Viz** is a lightweight, dependency-encapsulated C++17 library for **2D/3D data visualization** and **SMT constraint solving**, built on top of [Diligent Engine](https://github.com/DiligentGraphics/DiligentEngine) and [Z3](https://github.com/Z3Prover/z3).

It is designed with an Arduino-like setup + single-loop philosophy: minimal boilerplate, fast compilation, self-contained public headers, and full interactive control.

---

## Gallery

| **Two-Source 3D Wave Interference**<br>`surface_3d`, `sphere_3d`, `cylinder_3d`, `label_3d` | **Chaotic Lorenz Attractor**<br>Twin diverging RK4 orbits (`dx₀ = 0.05`) + floor shadow |
| :---: | :---: |
| ![Two-Source Wave Interference](gallery/01_two_source_interference.png)<br>[▶ Watch video](gallery/01_two_source_interference.mp4) | ![Chaotic Lorenz Attractor](gallery/02_lorenz_attractor.png)<br>[▶ Watch video](gallery/02_lorenz_attractor.mp4) |
| **Magnetic Torus Mesh & Field Lines**<br>`mesh_3d`, `vector_field_3d`, `curve_3d`, `sphere_3d` | **3D Multi-Optimizer Gradient Descent**<br>4 momentum optimizers racing on a `64×64` loss surface |
| ![Magnetic Torus Field](gallery/03_magnetic_torus_field.png)<br>[▶ Watch video](gallery/03_magnetic_torus_field.mp4) | ![3D Gradient Descent Race](gallery/04_gradient_descent_race.png)<br>[▶ Watch video](gallery/04_gradient_descent_race.mp4) |
| **2D Multi-Vortex Flow & Streamlines**<br>`heatmap_2d`, `vector_field_2d`, thick `polyline_2d` | **2D Fourier Epicycles**<br>6 rotating harmonic circles synthesizing a square wave |
| ![2D Vortex Flow](gallery/05_2d_vortex_flow.png)<br>[▶ Watch video](gallery/05_2d_vortex_flow.mp4) | ![2D Fourier Epicycles](gallery/06_2d_fourier_epicycles.png)<br>[▶ Watch video](gallery/06_2d_fourier_epicycles.mp4) |
| **Z3 SMT 3D Dodecahedron 3-Coloring**<br>20-vertex, 30-edge graph solved live with `Viz::Smt` | **Z3 SMT 3D Balanced Box Packer**<br>Non-overlapping layout + center-of-mass & obstacle constraints |
| ![SMT Dodecahedron Coloring](gallery/07_smt_dodecahedron.png)<br>[▶ Watch video](gallery/07_smt_dodecahedron.mp4) | ![SMT Balanced Box Packer](gallery/08_smt_box_packer.png)<br>[▶ Watch video](gallery/08_smt_box_packer.mp4) |

---

## Highlights

- **Zero Header Leakage:** Diligent, GLFW, and Z3 symbols are strictly `PRIVATE`. Consuming projects only `#include <viz/...>` without pulling in heavy graphics SDK headers.
- **Single-Loop Lifecycle (`viz::App`):** No complex application classes or nested callback trees. Just starting conditions and a single `for (; app.step(); )` loop.
- **Rich 2D & 3D Math Primitives:**
  - **2D:** Lines, quads, miter/bevel-joined thick polylines, circles, arrows, boxes with arbitrary rotation, heatmaps, vector fields, and lambda-driven function plots.
  - **3D:** Shaded/lit heightfield surfaces, cylinders, oriented 3D boxes, spheres, 3D vector fields, and meshes.
  - **Curves & Splines:** Quadratic/Cubic Bézier curves, Catmull-Rom splines, and open/closed parametric space curves.
  - **Overlay Labels:** Screen-space text projected from 2D/3D world coordinates.
- **Built-in Async Photo & Video Capture:**
  - **Photos:** Inbuilt lossless `.png`, `.bmp`, and `.ppm` writers (zero external tools) plus `.jpg`/`.webp` via `ffmpeg`, using async GPU fence readback and a background encoder thread.
  - **Video:** Ring-buffered GPU staging capture piped to `ffmpeg` for `.mp4` (H.264), `.webm` (VP9), or `.gif` with optional fixed-timestep (`fixed_dt`) recording.
  - **Zero Boilerplate UI & Hotkeys:** Automatic `F12` screenshot, `F9` recording toggle, top-right ImGui `Shot (F12)` / `Rec (F9)` bar, live `Saving...` status, and non-blocking window close while background saves finish.
- **Automatic GPU Selection:** Automatically selects the discrete Vulkan GPU when available (with NVIDIA PRIME offload support on hybrid Linux systems) across both the playground and external projects.
- **Interactive Picking:** Built-in 2D screen-to-world conversion, 3D ray generation, and ray-vs-box / ray-vs-plane / ray-vs-sphere intersection queries.
- **SMT/SAT Integration (`Viz::Smt`):** First-class Z3 C++17 expression builder for Boolean SAT, integer/real arithmetic, and cardinality constraints (`distinct`, `at_most_one`, `sum`).
- **3-Way Modular Consumption:** Consume **just the visualizer** (`Viz::Viz`), **just the SMT solver** (`Viz::Smt`, zero graphics deps for headless servers), or **both** (`Viz::All`).

---

## Directory Structure

```text
viz/
├── cmake/                      # Package configuration templates
├── dependencies/               # Submodules (DiligentEngine, Z3)
├── examples/                   # Interactive demo suite & playground
│   ├── main.cpp                # Interactive demo launcher entrypoint & menu loop
│   ├── demo.hpp                # Modular demo registry
│   ├── curves.cpp              # 2D/3D Parametric curves & Catmull-Rom splines
│   ├── gradient.cpp            # 3D surface optimization & 2D gradient field
│   ├── smt_packer.cpp          # Z3 2D/3D interactive box packer
│   ├── smt_nqueens.cpp         # Interactive N-Queens constraint solver
│   ├── wave.cpp                # 3D surface ripples & rotating geometry
│   └── gallery.cpp             # capture and export demos
├── viz/
│   ├── include/viz/            # Public, dependency-free headers
│   │   ├── app.hpp             # High-level application runner & capture hooks
│   │   ├── camera.hpp          # 2D ortho & 3D orbit cameras + ray picking
│   │   ├── renderer.hpp        # 2D/3D batch renderer
│   │   ├── smt.hpp             # Z3 SMT/SAT wrapper
│   │   ├── types.hpp           # Colors, vectors, rays, input keys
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
                    libxi-dev libvulkan-dev vulkan-tools ffmpeg
```

*(Note: `ffmpeg` is only needed for video recording and `.jpg`/`.webp` screenshots; `.png`, `.bmp`, and `.ppm` screenshots work without it.)*

Clone with submodules:

```bash
git clone --recurse-submodules https://github.com/rakshitx1/viz.git
cd viz
```

### Build & Run the Demo Playground

```bash
# Debug build and run
./run.sh

# Release build
./run.sh r
```

### Script Usage (`./run.sh`)

```text
Usage: ./run.sh [flags...]
  r / rd / mr   Release / RelWithDebInfo / MinSizeRel (default: Debug)
  c             Clean build directory
  cfg           Force CMake reconfigure
  i             Install locally to ~/.local (or $INSTALL_PREFIX)
  u             Uninstall from ~/.local (works even without build/)
  e             Skip building/running examples
  nr            Build/install without running VizPlayground
  g             Enable discrete GPU offload (NVIDIA/AMD)
  n             Disable Ninja (use default generator)
  s             Set BUILD_SHARED_LIBS=ON (default: OFF)
  p             Disable parallel build
  v             Verbose build output
  l / -log      Disable writing stdout + stderr to build/log.txt
  h             Show this help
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
- Customize hotkeys or hide the top-right capture bar via `viz::AppDesc` (`show_capture_ui`, `capture_include_ui`, `screenshot_key`, `record_key`).

---

## Using `Viz` in External Projects

Install `Viz` locally to `~/.local`:

```bash
./run.sh i nr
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
find_package(Viz REQUIRED)
target_link_libraries(my_app PRIVATE Viz::All) # or Viz::Viz Viz::Smt
```

### Mode 2: Direct Command Line (`clang++` / `g++`)

Add `~/.local` paths to your environment (e.g. in `~/.bashrc`):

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

---

## License

This project is licensed under the [MIT License](LICENSE.md).
