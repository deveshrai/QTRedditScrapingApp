#!/bin/sh
# Adds Reddit PDF to this user's application menu. The app stays in this folder.
set -e
here=$(cd "$(dirname "$0")" && pwd)
mkdir -p ~/.local/share/applications ~/.local/share/icons/hicolor/256x256/apps
cp "$here/redditpdf-widgets.png" ~/.local/share/icons/hicolor/256x256/apps/redditpdf-widgets.png
sed "s|^Exec=.*|Exec=\"$here/bin/RedditPDFWidgets\"|" "$here/redditpdf-widgets.desktop" > ~/.local/share/applications/redditpdf-widgets.desktop
echo "Reddit PDF is in your application menu."
