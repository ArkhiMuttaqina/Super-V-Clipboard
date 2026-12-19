# Releasing

Releases are automatic. Every push to `main` runs `.github/workflows/release.yml`:

1. **Version** — `packaging/scripts/next-version.sh` reads the Conventional Commits
   since the last `v*` tag. `feat` → minor, `fix`/`perf`/`revert` → patch,
   `type!:` or `BREAKING CHANGE` → major (minor while the version is `0.x`).
   Only `docs`/`chore`/`ci`/`test`/`style`/`build`/`refactor` commits release nothing.
   The first run ships the version already in `Cargo.toml` (`v0.1.0`). The bump is
   committed back as `chore(release): vX.Y.Z [skip ci]`.
2. **Build** (in the target distro's own container, so the linked GTK/libadwaita are the right ones):

   | Output | Built on |
   |---|---|
   | `.deb` | Ubuntu 24.04 (also Mint 22, Pop!_OS, elementary…), Debian 13 |
   | `.rpm` | Fedora 42, Fedora 43 |
   | `.pkg.tar.zst` | Arch Linux (`makepkg`) |
   | `.tar.gz` | generic: `sudo tar -C / -xzf …` |

3. **GitHub release** with every artifact, `SHA256SUMS` and grouped release notes.
4. **AUR** — `super-v-clipboard` (pinned to the new tag) and `super-v-clipboard-git`
   (follows `main`, so `yay -Syu` tracks upstream even between releases).
5. **apt / rpm repositories** on GitHub Pages (opt-in, see below).

Force a level from *Actions → Release → Run workflow* (`patch`/`minor`/`major`).
Dependabot opens a weekly grouped PR for crates and Actions; merging it (`fix(deps):`)
ships as a patch release.

Commit with Conventional Commit subjects — that is the only input the pipeline needs.

## One-time setup

| What | Where | Needed for |
|---|---|---|
| `AUR_SSH_PRIVATE_KEY` | Settings → Secrets → Actions. An ed25519 key whose public half is on your AUR account. Create both AUR packages once by pushing a first commit, or let the first CI push create them. | AUR (skipped with a notice when missing) |
| Pages source = *GitHub Actions* and variable `PAGES_REPOS=true` | Settings → Pages / Variables | apt + rpm repos |
| `REPO_GPG_PRIVATE_KEY` (optional) | Secrets. ASCII-armored private key, no passphrase | Signed repos. Without it the apt line uses `[trusted=yes]` and `gpgcheck` stays off |
| Allow Actions to push to `main` | Settings → Actions → General, and no branch protection that blocks `github-actions[bot]` | The version-bump commit |

Everything else uses the built-in `GITHUB_TOKEN`.

## Install (end users)

- Arch: `yay -S super-v-clipboard` (or `super-v-clipboard-git`)
- Ubuntu / Debian: `sudo apt install ./super-v-clipboard_*_ubuntu-24.04_amd64.deb`
- Fedora: `sudo dnf install ./super-v-clipboard_*_fedora-42_amd64.rpm`
- Other: `sudo tar -C / -xzf super-v-clipboard-*-linux-x86_64.tar.gz`
- With Pages enabled: the repository instructions are at
  `https://arkhimuttaqina.github.io/Super-V-Clipboard/`.

Log out and back in once. The overlay registers the `Super+V` shortcut and enables
the bundled GNOME extension for the user on its first start.

## Local checks

- `tools/ci-smoke.sh target/release` — daemon + overlay pagination smoke test.
  The socket path is fixed, so on a machine with a live daemon run it inside
  `unshare -rm sh -c 'mount -t tmpfs tmpfs /tmp && tools/ci-smoke.sh target/release'`.
- `packaging/scripts/build-package.sh deb ubuntu-24.04` inside a matching container.
- `packaging/scripts/next-version.sh` prints what the next release would be.

Not covered yet: arm64 packages, Flatpak (the shell extension and the user
services do not fit its sandbox), openSUSE.
