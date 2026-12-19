#!/usr/bin/env bash
# Decide the next release from Conventional Commits since the last v* tag.
#
#   feat            -> minor      fix, perf, revert -> patch
#   "!" / BREAKING  -> major      (minor while the major version is still 0)
#   docs/chore/ci/test/style/build/refactor alone -> no release
#
# Usage: next-version.sh [auto|patch|minor|major]
# Prints KEY=VALUE lines (release, version, tag, previous) and writes the same
# to $GITHUB_OUTPUT when set. The first release ships Cargo.toml's version as is.
set -euo pipefail
force="${1:-auto}"
cd "$(git rev-parse --show-toplevel)"

current=$(sed -n '/^\[workspace.package\]/,/^$/s/^version = "\(.*\)"/\1/p' Cargo.toml)
prev_tag=$(git describe --tags --abbrev=0 --match 'v[0-9]*' 2>/dev/null || true)

emit() {
    printf '%s\n' "$@"
    [ -n "${GITHUB_OUTPUT:-}" ] && printf '%s\n' "$@" >> "$GITHUB_OUTPUT"
    return 0
}

if [ -z "$prev_tag" ]; then
    emit "release=true" "version=$current" "tag=v$current" "previous="
    exit 0
fi

base="${prev_tag#v}"
range="$prev_tag..HEAD"
level=none
while IFS= read -r -d '' msg; do
    subject=${msg%%$'\n'*}
    case "$subject" in chore\(release\)*|Merge\ *) continue ;; esac
    if [[ "$subject" =~ ^[a-z]+(\([^\)]*\))?!: ]] || grep -q '^BREAKING[ -]CHANGE' <<<"$msg"; then
        level=major
    elif [[ "$subject" =~ ^feat(\(|:|!) ]]; then
        [ "$level" = major ] || level=minor
    elif [[ "$subject" =~ ^(fix|perf|revert)(\(|:|!) ]]; then
        [ "$level" = none ] && level=patch
    fi
done < <(git log --format='%B%x00' "$range")

case "$force" in patch|minor|major) level=$force ;; esac
if [ "$level" = none ]; then
    emit "release=false" "version=$base" "tag=$prev_tag" "previous=$prev_tag"
    exit 0
fi

IFS=. read -r maj min pat <<<"$base"
if [ "$level" = major ] && [ "$maj" = 0 ]; then level=minor; fi
case "$level" in
    major) maj=$((maj + 1)); min=0; pat=0 ;;
    minor) min=$((min + 1)); pat=0 ;;
    patch) pat=$((pat + 1)) ;;
esac
next="$maj.$min.$pat"
emit "release=true" "version=$next" "tag=v$next" "previous=$prev_tag"
