#!/usr/bin/env bash
# Build the binaries and one native package. Usage: build-package.sh <deb|rpm> <tag>
# <tag> names the target distro in the file name, e.g. ubuntu-24.04, fedora-42.
# Output: out/super-v-clipboard_<version>_<tag>_amd64.<deb|rpm>
set -euo pipefail
fmt="${1:?deb|rpm}"; tag="${2:?distro tag}"
export PATH="$HOME/.cargo/bin:$PATH"
cd "$(git rev-parse --show-toplevel 2>/dev/null || dirname "$0"/../..)"

version=$(sed -n '/^\[workspace.package\]/,/^$/s/^version = "\(.*\)"/\1/p' Cargo.toml)
NFPM_VERSION="${NFPM_VERSION:-2.49.2}"

make build
rm -rf stage && make install-system DESTDIR="$PWD/stage" SYSROOT=/usr

if ! command -v nfpm >/dev/null 2>&1; then
  curl -sSfL "https://github.com/goreleaser/nfpm/releases/download/v${NFPM_VERSION}/nfpm_${NFPM_VERSION}_Linux_x86_64.tar.gz" \
    | tar -xz -C /usr/local/bin nfpm
fi

mkdir -p out
VERSION="$version" nfpm package -f packaging/nfpm.yaml -p "$fmt" \
  -t "out/super-v-clipboard_${version}_${tag}_amd64.${fmt}"
ls -la out
