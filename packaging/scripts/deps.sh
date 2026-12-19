#!/bin/sh
# Install build dependencies + a Rust toolchain. Usage: deps.sh <deb|rpm>
# Runs as root inside the distro's container image.
set -eu
case "${1:?deb|rpm}" in
  deb)
    export DEBIAN_FRONTEND=noninteractive
    apt-get update -qq
    apt-get install -y -qq --no-install-recommends \
      build-essential pkg-config git curl ca-certificates make binutils xz-utils \
      libgtk-4-dev libadwaita-1-dev libx11-dev libxfixes-dev libxtst-dev libwayland-dev
    ;;
  rpm)
    dnf -y -q install gcc make pkgconf-pkg-config git curl tar gzip binutils xz \
      gtk4-devel libadwaita-devel libX11-devel libXfixes-devel libXtst-devel wayland-devel
    ;;
  *) echo "unknown family $1" >&2; exit 1 ;;
esac
if ! command -v cargo >/dev/null 2>&1 && [ ! -x "$HOME/.cargo/bin/cargo" ]; then
  curl -sSf https://sh.rustup.rs | sh -s -- -y --profile minimal --default-toolchain stable >/dev/null
fi
