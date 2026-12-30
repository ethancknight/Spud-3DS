#!/usr/bin/env bash
# Makes everything the 3DS needs, in output/sdcard.
# Usage: bash build.sh
cd "$(dirname "$0")" || exit 1
export DEVKITPRO="${DEVKITPRO:-/opt/devkitpro}"
export DEVKITARM="${DEVKITARM:-$DEVKITPRO/devkitARM}"
place=output/sdcard/3ds/spud

echo "1 of 2: converting your Brotato files"
bash check.sh --pack "$place/data.pak" "$@" || exit 1

echo "2 of 2: building the 3DS program"
make -C app || { echo "The build failed. Copy the text above into the chat."; exit 1; }
cp app/spud.3dsx "$place/" || exit 1

echo
echo "Done. Copy the '3ds' folder from output/sdcard onto your SD card."
