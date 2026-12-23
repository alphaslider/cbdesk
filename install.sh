#!/bin/sh
# Installs cbdesk for the current user. Your edited config files are kept.
set -e
cd "$(dirname "$0")"
# Installs only what cbdesk needs, and only what is missing. No extra apps.
need=""
for p in build-essential pkg-config libx11-dev libxft-dev libimlib2-dev xserver-xephyr xauth \
         xterm mousepad feh htop fonts-dejavu-core procps xdg-utils; do
  dpkg -s "$p" >/dev/null 2>&1 || need="$need $p"
done
if [ -n "$need" ]; then
  echo "Installing:$need"
  sudo apt-get update
  sudo apt-get install -y $need
fi
make
mkdir -p "$HOME/.local/bin" "$HOME/.local/share/applications" "$HOME/.config/cbdesk"
for f in cbwm cbdock cbclock cbconky cbfm cbdesk-start; do install -m 755 "$f" "$HOME/.local/bin/$f"; done
for f in theme.conf menu.xml autostart; do
  [ -e "$HOME/.config/cbdesk/$f" ] || cp "config/$f" "$HOME/.config/cbdesk/$f"
done
cat > "$HOME/.local/share/applications/cbdesk.desktop" <<DESK
[Desktop Entry]
Type=Application
Name=cbdesk
Exec=$HOME/.local/bin/cbdesk-start
Terminal=false
Categories=System;
DESK
echo "Done. Open 'cbdesk' from the Chrome launcher, or run: ~/.local/bin/cbdesk-start"
