#!/bin/bash
# Per-user install: binary in ~/.local/bin, engine registered via an IBus component file.
set -e
cd "$(dirname "$0")"
[ -x openkey-ibus ] || ./build.sh
mkdir -p ~/.local/bin ~/.config/autostart
install -m755 openkey-ibus ~/.local/bin/openkey-ibus
# ibus-daemon only reads system component dirs (needs root), so run the engine at login;
# it registers itself with the daemon on start.
mkdir -p ~/.local/share/openkey; cp -r icons openkey-settings.py ~/.local/share/openkey/
cat > ~/.config/autostart/openkey-ibus.desktop <<X
[Desktop Entry]
Type=Application
Name=OpenKey (IBus engine)
Exec=$HOME/.local/bin/openkey-ibus
X
pkill -x openkey-ibus || true
(setsid ~/.local/bin/openkey-ibus >/dev/null 2>&1 &)
sleep 2
echo "Xong. Bat: ibus engine openkey"
