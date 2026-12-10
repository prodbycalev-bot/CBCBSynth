#!/usr/bin/env bash
# Development dependencies for building Relic on Debian/Ubuntu.
#
# JUCE builds a helper tool (juceaide) at CMake configure time, and that links juce_gui_basics, so
# the X11/freetype/fontconfig headers are required even for a headless build of the core libraries.
# Without them, configure fails with a missing <X11/extensions/Xrandr.h>.
#
# ALSA and JACK are needed for the standalone build's audio device layer. libcurl is NOT required:
# the build sets JUCE_USE_CURL=0 (see cmake/RelicHelpers.cmake).

set -euo pipefail

PACKAGES=(
    # Toolchain
    build-essential
    cmake
    ninja-build
    # JUCE GUI / juceaide
    libx11-dev
    libxcomposite-dev
    libxcursor-dev
    libxext-dev
    libxinerama-dev
    libxrandr-dev
    libxrender-dev
    libxcb1-dev
    libfreetype6-dev
    libfontconfig1-dev
    # OpenGL (juce_opengl; see ADR-009 — not enabled by default, but the module still compiles)
    libglu1-mesa-dev
    mesa-common-dev
    # Audio device backends for the standalone app
    libasound2-dev
    libjack-jackd2-dev
    # Sanitizer runtimes for the ci-linux-asan preset. Without this, clang accepts
    # -fsanitize=address,undefined and then fails at link with "cannot find
    # libclang_rt.asan-x86_64.a", which reads like a broken compiler rather than a missing package.
    libclang-rt-18-dev
    # Headless display for pluginval and clap-validator, which open an editor.
    xvfb
)

SUDO=""
if [[ "$(id -u)" -ne 0 ]]; then
    SUDO="sudo"
fi

$SUDO apt-get update
DEBIAN_FRONTEND=noninteractive $SUDO apt-get install -y "${PACKAGES[@]}"

echo
echo "Done. Next:"
echo "  cmake --preset dev-debug"
echo "  cmake --build --preset dev-debug"
echo "  ctest --preset dev-debug"
