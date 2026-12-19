#!/bin/sh
# Only on real removal: deb passes "remove", rpm passes 0. Upgrades keep the units enabled.
case "$1" in
    remove|0) systemctl --global disable super-v-clipboard.service super-v-x11watch.service >/dev/null 2>&1 || true ;;
esac
exit 0
