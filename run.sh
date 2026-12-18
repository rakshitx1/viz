#!/bin/bash
set -euo pipefail

# Colors & helpers
RED='\033[31m'
GREEN='\033[32m'
BLUE='\033[34m'
NC='\033[0m'

info() { echo -e "${BLUE}$*${NC}"; }
warn() { echo -e "${RED}$*${NC}"; }
die()  { warn "$*"; exit 1; }

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" >/dev/null 2>&1 && pwd)"
cd "$SCRIPT_DIR" || die "Failed to navigate to script directory."

# Defaults
GENERATOR="Ninja"
BUILD_TYPE="Debug"
LIB_TYPE="Static"
PARALLEL=true
VERBOSE=false
CLEAN=false
RECONFIGURE=false
GPU=false
EXAMPLES=true
INSTALL=false
UNINSTALL=false
RUN=true
LOG=true
LOG_FILE="build/log.txt"
INSTALL_PREFIX="${INSTALL_PREFIX:-$HOME/.local}"

usage() {
    cat <<EOF
Usage: ./run.sh [flags...]
  r / rd / mr   Release / RelWithDebInfo / MinSizeRel (default: Debug)
  c             Clean build directory
  cfg           Force CMake reconfigure
  i             Install locally (default prefix: ~/.local)
  u             Uninstall locally (works even without build/)
  e             Skip building/running examples
  nr            Build/install without running VizPlayground
  g             Enable discrete GPU offload (NVIDIA/AMD)
  n             Disable Ninja (use default generator)
  s             Set BUILD_SHARED_LIBS=ON (default: OFF)
  p             Disable parallel build
  v             Verbose build output
  l / -log      Disable saving stdout + stderr to build/log.txt
  h             Show this help
EOF
    exit 0
}

for arg in "$@"; do
    case "${arg,,}" in
        r)            BUILD_TYPE="Release" ;;
        rd)           BUILD_TYPE="RelWithDebInfo" ;;
        mr)           BUILD_TYPE="MinSizeRel" ;;
        n)            GENERATOR="Default" ;;
        p)            PARALLEL=false ;;
        v)            VERBOSE=true ;;
        c)            CLEAN=true ;;
        cfg)          RECONFIGURE=true ;;
        s)            LIB_TYPE="Shared" ;;
        g)            GPU=true ;;
        e)            EXAMPLES=false; RUN=false ;;
        i)            INSTALL=true ;;
        u)            UNINSTALL=true ;;
        nr)           RUN=false ;;
        l|log|-log)   LOG=false ;;
        h|--help)     usage ;;
        *)            warn "Invalid argument: $arg" ;;
    esac
done

# Clean before opening build/log.txt so the log file isn't deleted mid-run
if [[ "$CLEAN" == true && -z "${_VIZ_LOGGING:-}" && -d build ]]; then
    rm -rf build
fi

# Re-exec through Python logger: keep colored terminal output, write UTC-stamped clean text to build/log.txt
if [[ "$LOG" == true && -z "${_VIZ_LOGGING:-}" ]]; then
    export _VIZ_LOGGING=1
    mkdir -p "$(dirname "$LOG_FILE")"
    set +e
    "$0" "$@" 2>&1 | python3 -u -c '
import sys, re
from datetime import datetime, timezone

ansi = re.compile(r"\x1b\[[0-9;?]*[A-Za-z]|\r")
with open(sys.argv[1], "w", encoding="utf-8") as f:
    try:
        for line in sys.stdin:
            sys.stdout.write(line)
            sys.stdout.flush()
            ts = datetime.now(timezone.utc).strftime("%Y-%m-%dT%H:%M:%S.%f")[:-3] + "Z"
            f.write(f"[{ts}] " + ansi.sub("", line))
            f.flush()
    except KeyboardInterrupt:
        pass
' "$LOG_FILE"
    exit "${PIPESTATUS[0]}"
fi

trap 'rc=$?; if [ $rc -eq 0 ]; then echo -e "${GREEN}Program exited successfully.${NC}"; else echo -e "${RED}Program exited with status $rc.${NC}"; fi' EXIT

# Fallback if Ninja isn't installed
if [[ "$GENERATOR" == "Ninja" ]] && ! command -v ninja &>/dev/null; then
    warn "Ninja not found, falling back to default generator."
    GENERATOR="Default"
fi

# GPU offload setup
GPU_VENDOR="Off"
if [[ "$GPU" == true ]]; then
    if command -v nvidia-smi &>/dev/null; then
        export __NV_PRIME_RENDER_OFFLOAD=1
        export __GLX_VENDOR_LIBRARY_NAME=nvidia
        GPU_VENDOR="NVIDIA"
    elif command -v rocm-smi &>/dev/null; then
        export HSA_ENABLE_SDMA=0
        GPU_VENDOR="AMD"
    else
        warn "No NVIDIA or AMD GPU found; running without GPU offload."
    fi
fi

# Summary
info "\n#############################################"
printf "${BLUE}%-18s %s${NC}\n" \
    "Generator:"    "$GENERATOR" \
    "Build Type:"   "$BUILD_TYPE" \
    "Diligent:"     "$LIB_TYPE" \
    "Parallel:"     "$PARALLEL" \
    "Verbose:"      "$VERBOSE" \
    "Clean:"        "$CLEAN" \
    "GPU:"          "$GPU_VENDOR" \
    "Examples:"     "$EXAMPLES" \
    "Run:"          "$RUN" \
    "Install:"      "$( [[ "$INSTALL" == true ]] && echo "$INSTALL_PREFIX" || echo "false" )" \
    "Uninstall:"    "$UNINSTALL" \
    "Log File:"     "$( [[ "$LOG" == true ]] && echo "$LOG_FILE" || echo "false" )"
info "#############################################\n"

# Uninstall (independent of build/, also cleans install_manifest.txt if present)
if [[ "$UNINSTALL" == true ]]; then
    info "Uninstalling Viz from $INSTALL_PREFIX..."
    if [[ -f build/install_manifest.txt ]]; then
        xargs -d '\n' rm -f < build/install_manifest.txt || true
    fi
    rm -f \
        "$INSTALL_PREFIX/lib"/libViz.so* \
        "$INSTALL_PREFIX/lib"/libVizSmt.so* \
        "$INSTALL_PREFIX/lib/x86_64-linux-gnu"/libViz.so* \
        "$INSTALL_PREFIX/lib/x86_64-linux-gnu"/libVizSmt.so*
    rm -rf \
        "$INSTALL_PREFIX/include/viz" \
        "$INSTALL_PREFIX/lib/cmake/Viz" \
        "$INSTALL_PREFIX/lib/x86_64-linux-gnu/cmake/Viz"
    info "Uninstalled Viz from $INSTALL_PREFIX."
    if [[ "$INSTALL" == false ]]; then
        exit 0
    fi
fi

# Configure only when needed (Ninja re-runs CMake automatically if CMakeLists.txt changes)
CONFIG_SIG="$GENERATOR|$BUILD_TYPE|$LIB_TYPE|$EXAMPLES"
if [[ "$RECONFIGURE" == true || ! -f build/CMakeCache.txt || ! -f build/.viz_config || "$(cat build/.viz_config)" != "$CONFIG_SIG" ]]; then
    CMAKE_ARGS=(
        -S . -B build
        -DCMAKE_BUILD_TYPE="$BUILD_TYPE"
        -DBUILD_SHARED_LIBS="$( [[ "$LIB_TYPE" == "Shared" ]] && echo ON || echo OFF )"
        -DVIZ_BUILD_EXAMPLES="$( [[ "$EXAMPLES" == true ]] && echo ON || echo OFF )"
    )
    if [[ "$GENERATOR" == "Ninja" ]]; then
        CMAKE_ARGS+=(-G Ninja)
    fi

    cmake "${CMAKE_ARGS[@]}"
    echo "$CONFIG_SIG" > build/.viz_config
else
    info "Skipping CMake configure (unchanged; pass 'cfg' to force)."
fi

# Build
BUILD_ARGS=(--build build --config "$BUILD_TYPE")
if [[ "$PARALLEL" == true ]]; then BUILD_ARGS+=(--parallel); fi
if [[ "$VERBOSE" == true ]];  then BUILD_ARGS+=(--verbose); fi

cmake "${BUILD_ARGS[@]}"

# Install (only Viz component — skips Diligent and Z3 install rules)
if [[ "$INSTALL" == true ]]; then
    info "Installing Viz to $INSTALL_PREFIX..."
    cmake --install build --config "$BUILD_TYPE" --prefix "$INSTALL_PREFIX" --component Viz
fi

# Run
if [[ "$RUN" == true && "$EXAMPLES" == true ]]; then
    cd examples
    info "Running VizPlayground..."
    "../build/$BUILD_TYPE-$LIB_TYPE/Examples/VizPlayground"
fi
