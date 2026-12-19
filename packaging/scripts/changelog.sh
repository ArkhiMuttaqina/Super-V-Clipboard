#!/usr/bin/env bash
# Markdown release notes from Conventional Commits in <range> (default: since
# the last tag). Usage: changelog.sh [PREV_TAG]
set -euo pipefail
prev="${1:-}"
range="${prev:+$prev..}HEAD"
section() {  # title regex
    local out
    out=$(git log --format='%s (%h)' "$range" | grep -E "$2" | grep -v '^chore(release)' | sed -E 's/^[a-z]+(\(([^)]*)\))?!?: /- **\2** /; s/^- \*\*\*\* /- /' || true)
    [ -n "$out" ] && printf '### %s\n%s\n\n' "$1" "$out"
    return 0
}
section "Features" '^feat(\(|:|!)'
section "Fixes" '^fix(\(|:|!)'
section "Performance" '^perf(\(|:|!)'
section "Other changes" '^(refactor|revert|build|ci|docs)(\(|:|!)'
