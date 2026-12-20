#!/usr/bin/env bash
set -euo pipefail

# ============================================================
# Colors and helpers
# ============================================================

RED='\033[31m'
GREEN='\033[32m'
BLUE='\033[34m'
NC='\033[0m'

info() { echo -e "${BLUE}$*${NC}"; }
warn() { echo -e "${RED}$*${NC}"; }
die()  { warn "$*"; exit 1; }

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" >/dev/null 2>&1 && pwd)"
cd "$SCRIPT_DIR" || die "Failed to navigate to script directory."

# ============================================================
# Defaults
# ============================================================

GENERATOR="Ninja"
BUILD_TYPE="Debug"
LIB_TYPE="Static"

PARALLEL=true
VERBOSE=false

CLEAN=false
RECONFIGURE=false

EXAMPLES=true
GALLERY=false
TESTS=false

INSTALL=false
UNINSTALL=false

RUN=true

LOG=true
LOG_FILE="build/log.txt"

INSTALL_PREFIX="${INSTALL_PREFIX:-$HOME/.local}"

# ============================================================
# Help
# ============================================================

usage() {
    cat <<EOF
Usage: ./run.sh [flags...]

Build configuration:
  r             Release build (default: Debug)
  rd            RelWithDebInfo build
  mr            MinSizeRel build
  n             Use default CMake generator instead of Ninja
  s             Build shared libraries (default: static)

Build targets:
  e             Disable examples
  a             Enable gallery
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

Notes:
  - Examples are enabled by default.
  - Gallery is disabled by default.
  - Examples and gallery are independent.
  - Tests take priority over all application execution.
  - When 't' is specified, only the test suite is executed.
  - 'nr' suppresses application execution, not test execution.
  - 'u' works independently of an existing build directory.
EOF
    exit 0
}

# ============================================================
# Argument parsing
# ============================================================

for arg in "$@"; do
    case "${arg,,}" in
        r)            BUILD_TYPE="Release" ;;
        rd)           BUILD_TYPE="RelWithDebInfo" ;;
        mr)           BUILD_TYPE="MinSizeRel" ;;

        n)            GENERATOR="Default" ;;
        s)            LIB_TYPE="Shared" ;;

        p)            PARALLEL=false ;;
        v)            VERBOSE=true ;;

        c)            CLEAN=true ;;
        cfg)          RECONFIGURE=true ;;

        e)            EXAMPLES=false ;;
        a)            GALLERY=true ;;
        t)            TESTS=true ;;

        i)            INSTALL=true ;;
        u)            UNINSTALL=true ;;

        nr)           RUN=false ;;

        l|log|-log)   LOG=false ;;

        h|--help)     usage ;;

        *)
            warn "Invalid argument: $arg"
            ;;
    esac
done

# Tests are an exclusive execution target.
# They must never launch examples or the gallery.
if [[ "$TESTS" == true ]]; then
    RUN=false
fi

# ============================================================
# Clean build directory
# ============================================================

# Clean before starting the logger so the log file is not
# deleted while the build is running.

if [[ "$CLEAN" == true && -z "${_VIZ_LOGGING:-}" && -d build ]]; then
    info "Cleaning build directory..."
    rm -rf build
fi

# ============================================================
# Logging
# ============================================================

# Re-execute through Python to preserve colored terminal output
# while saving clean, UTC-timestamped output to build/log.txt.

if [[ "$LOG" == true && -z "${_VIZ_LOGGING:-}" ]]; then
    export _VIZ_LOGGING=1

    mkdir -p "$(dirname "$LOG_FILE")"

    set +e

    "$0" "$@" 2>&1 | python3 -u -c '
import sys
import re
from datetime import datetime, timezone

ansi = re.compile(r"\x1b\[[0-9;?]*[A-Za-z]|\r")

with open(sys.argv[1], "w", encoding="utf-8") as f:
    try:
        for line in sys.stdin:
            sys.stdout.write(line)
            sys.stdout.flush()

            timestamp = datetime.now(timezone.utc).strftime(
                "%Y-%m-%dT%H:%M:%S.%f"
            )[:-3] + "Z"

            f.write(f"[{timestamp}] " + ansi.sub("", line))
            f.flush()

    except KeyboardInterrupt:
        pass
' "$LOG_FILE"

    exit "${PIPESTATUS[0]}"
fi

# ============================================================
# Exit status reporting
# ============================================================

trap '
    rc=$?
    if [[ $rc -eq 0 ]]; then
        echo -e "${GREEN}Program exited successfully.${NC}"
    else
        echo -e "${RED}Program exited with status $rc.${NC}"
    fi
' EXIT

# ============================================================
# Generator detection
# ============================================================

if [[ "$GENERATOR" == "Ninja" ]] && ! command -v ninja &>/dev/null; then
    warn "Ninja not found; falling back to the default generator."
    GENERATOR="Default"
fi

# ============================================================
# Configuration summary
# ============================================================

info "\n#############################################"

printf "${BLUE}%-18s %s${NC}\n" \
    "Generator:"   "$GENERATOR" \
    "Build Type:"  "$BUILD_TYPE" \
    "Library:"     "$LIB_TYPE" \
    "Parallel:"    "$PARALLEL" \
    "Verbose:"     "$VERBOSE" \
    "Clean:"       "$CLEAN" \
    "Examples:"    "$EXAMPLES" \
    "Gallery:"     "$GALLERY" \
    "Tests:"       "$TESTS" \
    "Run:"         "$RUN" \
    "Install:"     "$( [[ "$INSTALL" == true ]] && echo "$INSTALL_PREFIX" || echo false )" \
    "Uninstall:"   "$UNINSTALL" \
    "Log File:"    "$( [[ "$LOG" == true ]] && echo "$LOG_FILE" || echo false )"

info "#############################################\n"

# ============================================================
# Uninstall
# ============================================================

if [[ "$UNINSTALL" == true ]]; then
    info "Uninstalling Viz from $INSTALL_PREFIX..."

    for manifest in build/install_manifest.txt build/install_manifest_Viz.txt; do
        if [[ -f "$manifest" ]]; then
            while IFS= read -r file || [[ -n "$file" ]]; do
                if [[ -n "$file" ]]; then
                    rm -f -- "$file"
                fi
            done < "$manifest"
        fi
    done

    for libdir in \
        "$INSTALL_PREFIX/lib" \
        "$INSTALL_PREFIX/lib64" \
        "$INSTALL_PREFIX/lib/x86_64-linux-gnu"
    do
        [[ -d "$libdir" ]] || continue

        if [[ -f "$libdir/cmake/Viz/VizVendoredArchives.cmake" ]]; then
            while IFS= read -r rel; do
                if [[ -n "$rel" ]]; then
                    rm -f -- "$INSTALL_PREFIX/$rel"
                fi
            done < <(
                grep -oE '\$\{PACKAGE_PREFIX_DIR\}/[^;"[:space:]]+' \
                    "$libdir/cmake/Viz/VizVendoredArchives.cmake" 2>/dev/null \
                    | sed 's|\${PACKAGE_PREFIX_DIR}/||' || true
            )
        fi

        rm -f \
            "$libdir"/libViz.so* \
            "$libdir"/libVizSmt.so* \
            "$libdir"/libViz.a \
            "$libdir"/libVizSmt.a \
            "$libdir"/libz3.a \
            "$libdir"/libDiligent-GraphicsEngineVk-static.a \
            "$libdir"/libDiligent-GraphicsEngineOpenGL-static.a \
            "$libdir"/libDiligent-GraphicsEngineNextGenBase.a \
            "$libdir"/libDiligent-GraphicsEngine.a \
            "$libdir"/libDiligent-GraphicsAccessories.a \
            "$libdir"/libDiligent-GraphicsTools.a \
            "$libdir"/libDiligent-ShaderTools.a \
            "$libdir"/libDiligent-HLSL2GLSLConverterLib.a \
            "$libdir"/libDiligent-Common.a \
            "$libdir"/libDiligent-Primitives.a \
            "$libdir"/libDiligent-LinuxPlatform.a \
            "$libdir"/libDiligent-BasicPlatform.a \
            "$libdir"/libDiligent-Imgui.a \
            "$libdir"/libxxhash.a \
            "$libdir"/libspirv-cross-core.a \
            "$libdir"/libspirv-cross-glsl.a \
            "$libdir"/libSPIRV-Tools-opt.a \
            "$libdir"/libSPIRV-Tools.a \
            "$libdir"/libSPIRV.a \
            "$libdir"/libglslang.a \
            "$libdir"/libvolk.a \
            "$libdir"/libglew-static.a \
            "$libdir"/libXCBKeySyms.a
        rm -rf "$libdir/cmake/Viz"
    done

    rm -rf "$INSTALL_PREFIX/include/viz"

    info "Uninstalled Viz from $INSTALL_PREFIX."

    if [[ "$INSTALL" == false ]]; then
        exit 0
    fi
fi

# ============================================================
# CMake configuration
# ============================================================

# Include every build-affecting option in the signature.
# This ensures CMake reconfigures when options change.

CONFIG_SIG="$GENERATOR|$BUILD_TYPE|$LIB_TYPE|$EXAMPLES|$GALLERY|$TESTS"

if [[ "$RECONFIGURE" == true ]] ||
   [[ ! -f build/CMakeCache.txt ]] ||
   [[ ! -f build/.viz_config ]] ||
   [[ "$(cat build/.viz_config)" != "$CONFIG_SIG" ]]; then

    info "Configuring CMake..."

    CMAKE_ARGS=(
        -S .
        -B build
        -DCMAKE_BUILD_TYPE="$BUILD_TYPE"
        -DBUILD_SHARED_LIBS="$( [[ "$LIB_TYPE" == "Shared" ]] && echo ON || echo OFF )"
        -DVIZ_BUILD_EXAMPLES="$( [[ "$EXAMPLES" == true ]] && echo ON || echo OFF )"
        -DVIZ_BUILD_GALLERY="$( [[ "$GALLERY" == true ]] && echo ON || echo OFF )"
        -DVIZ_BUILD_TESTS="$( [[ "$TESTS" == true ]] && echo ON || echo OFF )"
    )

    if [[ "$GENERATOR" == "Ninja" ]]; then
        CMAKE_ARGS+=(-G Ninja)
    fi

    cmake "${CMAKE_ARGS[@]}"

    echo "$CONFIG_SIG" > build/.viz_config

else
    info "Skipping CMake configuration (unchanged; use 'cfg' to force)."
fi

# ============================================================
# Build
# ============================================================

info "Building..."

BUILD_ARGS=(
    --build build
    --config "$BUILD_TYPE"
)

if [[ "$PARALLEL" == true ]]; then
    BUILD_ARGS+=(--parallel)
fi

if [[ "$VERBOSE" == true ]]; then
    BUILD_ARGS+=(--verbose)
fi

cmake "${BUILD_ARGS[@]}"

# ============================================================
# Install
# ============================================================

if [[ "$INSTALL" == true ]]; then
    info "Installing Viz to $INSTALL_PREFIX..."

    cmake --install build \
        --config "$BUILD_TYPE" \
        --prefix "$INSTALL_PREFIX" \
        --component Viz
fi

# ============================================================
# Execute requested target
# ============================================================

# Tests take priority and are the only execution target
# whenever enabled. 'nr' does not suppress tests.

if [[ "$TESTS" == true ]]; then

    info "Running test suite..."

    ctest \
        --test-dir build \
        --output-on-failure \
        --timeout 120

elif [[ "$RUN" == true ]]; then

    if [[ "$GALLERY" == true ]]; then
        info "Running VizGallery..."
        "./build/$BUILD_TYPE-$LIB_TYPE/Examples/VizGallery"
    else
        info "Running VizPlayground..."
        "./build/$BUILD_TYPE-$LIB_TYPE/Examples/VizPlayground"
    fi

fi
