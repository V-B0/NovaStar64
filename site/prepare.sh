#!/bin/sh
# Copies the pictures, fonts and icon the site shares with the rest of the repo into site/, so there is one copy of
# each in git. The Pages workflow runs this before publishing; run it yourself to preview the site locally:
#   ./site/prepare.sh && python3 -m http.server -d site 8064
set -e
cd "$(dirname "$0")/.."
mkdir -p site/media/showcase site/fonts
cp docs/showcase/* site/media/showcase/
cp nova64/assets/fonts/Inter-Regular.ttf nova64/assets/fonts/Inter-SemiBold.ttf nova64/assets/fonts/Inter-Bold.ttf \
   nova64/assets/fonts/LICENSE-Inter-OFL.txt site/fonts/
cp nova64/assets/icon/Novastar-256.png site/icon.png
