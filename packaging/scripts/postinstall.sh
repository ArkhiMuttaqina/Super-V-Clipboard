#!/bin/sh
# deb/rpm post-install: turn the user services on for every user's next login.
systemctl --global enable super-v-clipboard.service super-v-x11watch.service >/dev/null 2>&1 || true
command -v update-desktop-database >/dev/null 2>&1 && update-desktop-database -q /usr/share/applications || true
echo "Super-V Clipboard installed. Log out and back in once to activate (Super+V)."
exit 0
