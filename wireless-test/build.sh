#!/usr/bin/env bash
# Makes the wireless test, in output/wireless-test.
# Usage: bash wireless-test/build.sh
cd "$(dirname "$0")" || exit 1
export DEVKITPRO="${DEVKITPRO:-/opt/devkitpro}"
export DEVKITARM="${DEVKITARM:-$DEVKITPRO/devkitARM}"
export PATH="$DEVKITPRO/tools/bin:$DEVKITARM/bin:$PATH"
place=../output/wireless-test
arch="-march=armv6k -mtune=mpcore -mfloat-abi=hard -mtp=soft"
mkdir -p "$place" || exit 1

arm-none-eabi-gcc -O2 -Wall -Wextra -mword-relocations -ffunction-sections $arch -D__3DS__ \
    -isystem "$DEVKITPRO/libctru/include" source/*.c \
    -specs=3dsx.specs -L"$DEVKITPRO/libctru/lib" -lctru -lm -o "$place/spud-wireless.elf" &&
smdhtool --create "Spud wireless test" "Checks if two 3DS systems can play together" "Personal build" \
    "$DEVKITPRO/libctru/default_icon.png" "$place/spud-wireless.smdh" &&
3dsxtool "$place/spud-wireless.elf" "$place/spud-wireless.3dsx" --smdh="$place/spud-wireless.smdh" ||
    { echo "The build failed. Copy the text above into the chat."; exit 1; }
rm -f "$place/spud-wireless.elf" "$place/spud-wireless.smdh"

echo
echo "Done. Copy spud-wireless.3dsx from output/wireless-test into the 3ds folder on both SD cards."
