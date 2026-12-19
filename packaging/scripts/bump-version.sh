#!/usr/bin/env bash
# Set the workspace version everywhere it is written down: Cargo.toml and the
# workspace members' entries in Cargo.lock. Usage: bump-version.sh 1.2.3
set -euo pipefail
v="${1:?usage: bump-version.sh X.Y.Z}"
[[ "$v" =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]] || { echo "bad version: $v" >&2; exit 1; }
cd "$(git rev-parse --show-toplevel)"

awk -v v="$v" '
    /^\[workspace.package\]/ { inpkg = 1 }
    inpkg && /^version = / { print "version = \"" v "\""; inpkg = 0; next }
    { print }' Cargo.toml > Cargo.toml.new && mv Cargo.toml.new Cargo.toml

if [ -f Cargo.lock ]; then
    awk -v v="$v" '
        /^name = "super-v-/ { ours = 1 }
        /^name = / && !/^name = "super-v-/ { ours = 0 }
        ours && /^version = / { print "version = \"" v "\""; ours = 0; next }
        { print }' Cargo.lock > Cargo.lock.new && mv Cargo.lock.new Cargo.lock
fi
echo "version -> $v"
