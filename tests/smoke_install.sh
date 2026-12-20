#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
SOURCE_DIR="$(dirname "$SCRIPT_DIR")"
BUILD_DIR="${1:-$SOURCE_DIR/build}"
TMP_ROOT="$(mktemp -d "${TMPDIR:-/tmp}/viz-smoke.XXXXXX")"
SMOKE_SOURCE="$TMP_ROOT/source"

cleanup() {
    rm -rf "$TMP_ROOT"
    rm -f "$BUILD_DIR/.viz_config"
}
trap cleanup EXIT

mkdir -p "$SMOKE_SOURCE"

cat > "$SMOKE_SOURCE/smt.cpp" << 'EOF'
#include <viz/smt.hpp>
int main() {
    viz::smt::Solver s;
    auto x = s.int_var("x");
    s.add(x + 2 == 5);
    return (s.solve() == viz::smt::Status::Sat && s.get_int(x) == 3) ? 0 : 1;
}
EOF

cat > "$SMOKE_SOURCE/viz.cpp" << 'EOF'
#include <viz/viz.hpp>
int main() {
    viz::WindowDesc d;
    d.title = "smoke";
    d.width = 64;
    d.height = 64;
    d.headless = true;

    viz::Window w(d);
    viz::Renderer r(w);
    w.begin_frame();
    r.sphere_3d({0.0f, 0.0f, 0.0f}, 0.5f, viz::Color::cyan());
    r.flush();
    w.end_frame();
    return w.readback_framebuffer().empty() ? 1 : 0;
}
EOF

cat > "$SMOKE_SOURCE/all.cpp" << 'EOF'
#include <viz/smt.hpp>
#include <viz/viz.hpp>
int main() {
    viz::smt::Solver s;
    auto x = s.int_var("x");
    s.add(x == 1);
    if (s.solve() != viz::smt::Status::Sat) {
        return 1;
    }

    viz::App app(viz::AppDesc{}.with_title("smoke").with_size(64, 64).with_headless(true));
    if (!app.step()) {
        return 1;
    }
    app.draw.point_3d({static_cast<float>(s.get_int(x)), 0.0f, 0.0f}, viz::Color::white());
    return 0;
}
EOF

cat > "$SMOKE_SOURCE/CMakeLists.txt" << 'EOF'
cmake_minimum_required(VERSION 3.20)
project(VizSmoke LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(Viz REQUIRED COMPONENTS Viz Smt All)

add_executable(s smt.cpp)
target_link_libraries(s PRIVATE Viz::Smt)

add_executable(v viz.cpp)
target_link_libraries(v PRIVATE Viz::Viz)

add_executable(a all.cpp)
target_link_libraries(a PRIVATE Viz::All)
EOF

CONSUMER_GEN_ARGS=()
if command -v ninja &>/dev/null; then
    CONSUMER_GEN_ARGS+=(-G Ninja)
fi

SUMMARY_LINES=()

for variant in static shared; do
    if [[ "$variant" == static ]]; then
        BUILD_SHARED_LIBS=OFF
    else
        BUILD_SHARED_LIBS=ON
    fi

    PREFIX="$TMP_ROOT/install-${variant}"
    CONSUMER_BUILD="$TMP_ROOT/consumer-${variant}"

    BUILD_GEN_ARGS=()
    if [[ ! -f "$BUILD_DIR/CMakeCache.txt" ]] && command -v ninja &>/dev/null; then
        BUILD_GEN_ARGS+=(-G Ninja)
    fi

    echo "Testing Release ${variant} package..."
    SUMMARY_LINES+=("Testing Release ${variant} package...")

    cmake -S "$SOURCE_DIR" -B "$BUILD_DIR" ${BUILD_GEN_ARGS[@]+"${BUILD_GEN_ARGS[@]}"} \
        -DCMAKE_BUILD_TYPE=Release \
        -DBUILD_SHARED_LIBS="$BUILD_SHARED_LIBS"
    cmake --build "$BUILD_DIR" --target Viz VizSmt --parallel
    cmake --install "$BUILD_DIR" --prefix "$PREFIX" --component Viz

    cmake -S "$SMOKE_SOURCE" -B "$CONSUMER_BUILD" ${CONSUMER_GEN_ARGS[@]+"${CONSUMER_GEN_ARGS[@]}"} \
        -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_PREFIX_PATH="$PREFIX"
    cmake --build "$CONSUMER_BUILD" --parallel

    for target_name in s v a; do
        rc=0
        "$CONSUMER_BUILD/$target_name" || rc=$?
        if [[ $rc -ne 0 ]]; then
            echo "FAIL: ${variant}/${target_name} failed (exit $rc)" >&2
            exit "$rc"
        fi
        echo "  [PASS] ${variant}/${target_name}"
        SUMMARY_LINES+=("  [PASS] ${variant}/${target_name}")
    done
done

echo ""
printf '%s\n' "${SUMMARY_LINES[@]}"
echo "All Release static/shared install smoke tests passed."
