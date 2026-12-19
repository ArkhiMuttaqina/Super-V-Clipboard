#!/usr/bin/env bash
# Build the Arch package from the working tree (the release tag does not exist
# yet at build time). Runs as a normal user: makepkg refuses root.
# Output: out/super-v-clipboard-<version>-1-x86_64.pkg.tar.zst
set -euo pipefail
root="$(git rev-parse --show-toplevel)"
version=$(sed -n '/^\[workspace.package\]/,/^$/s/^version = "\(.*\)"/\1/p' "$root/Cargo.toml")
work="$(mktemp -d)"
git -C "$root" archive --prefix="Super-V-Clipboard-$version/" -o "$work/src.tar.gz" HEAD
cp "$root"/packaging/arch/{PKGBUILD,super-v-clipboard.install} "$work/"
cd "$work"
sed -i -e "s/^pkgver=.*/pkgver=$version/" \
       -e "s|^source=.*|source=(\"super-v-clipboard-$version.tar.gz::file://$work/src.tar.gz\")|" PKGBUILD
makepkg -sf --noconfirm --skippgpcheck
mkdir -p "$root/out"
cp ./*.pkg.tar.zst "$root/out/"
