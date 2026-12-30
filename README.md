# Brotato to 3DS converter

Turns a decompiled copy of **your own** Brotato into data for a 3DS program.
Nothing from Brotato is stored in this tool. The `output` folder does hold data
from your copy, so keep that folder to yourself.

## Make the 3DS version

1. Open the devkitPro MSYS2 terminal.
2. `cd /c/devkitPro/Projects/brotato-converter`
3. `bash build.sh`
4. Copy the `3ds` folder from `output/sdcard` to the root of your SD card.
5. Start **Spud** from the Homebrew Launcher, or from the HOME Menu with the
   shortcut below.

If it says Python is missing, run `pacman -S --needed python` first.

`../brotato-full` is read and never changed. The 3DS program (`spud.3dsx`) holds
no Brotato content. All of it is in `data.pak`, made from your copy.

To change zoom, shop odds, volume and so on, edit `settings.ini` and
run `bash build.sh` again.

The music comes from your copy too and takes about 45 MB on the SD card.
`music_volume = 0` in `settings.ini` leaves it out.

`sharp.pak` (about 12 MB) is the art for high resolution.

## The Windows program

`SpudBuilder.exe` does the same without devkitPro or Python. Choose your
decompiled Brotato folder and a place for the 3DS files, then press Build. The
place can be your SD card. It holds nothing from Brotato, but the files it makes
do, so keep those to yourself.

GitHub makes the exe after every push, following `.github/workflows/builder.yml`:
it compiles `spud.3dsx`, runs the self-checks, packs `builder.py` into one file
and tries it. The newest one is on the repository's Releases page,
together with `spud.cia`, the shortcut below. A red X on the
Actions page means that push failed, and the last working exe stays up.

Windows may warn about an unknown publisher, because the exe isn't signed. To
change zoom, shop odds and so on, put a copy of `settings.ini` next to the exe.

## HOME Menu shortcut

`shortcut/spud.cia` puts Spud on the HOME Menu. Install it once with FBI. It
holds no part of the game: it asks Luma3DS to open `/3ds/spud/spud.3dsx` on the
SD card. New versions of the game don't need a new shortcut, as long as that
file keeps its name and place.

It needs the Homebrew Launcher on the HOME Menu, because Luma3DS opens homebrew
in its place. The files next to it are its source and `build.py`, which made it.

## Options

On the start screen, or with X while a fight is paused:

- **Music** and **Game sounds**: 0 to 10
- **Resolution**: Low is 400 x 240. High is 800 x 240 on the top screen with
  sharper art, and starts out on with a New 3DS. The bottom screen can only do
  320 x 240. The first 2DS can't do High
- **Zoom**: Far shows about 25% more of the map each way. `far_zoom` in
  `settings.ini` changes how much

## Controls

- Fight: Circle Pad or D-pad to move, START to pause
- Paused: START or A goes on, B goes to the menu so you can play this wave
  later, SELECT gives up the run,
  X opens the options
- During a fight, touch a weapon or item to pause and read about it. Touch it
  again or press A to go on. Touch "More" to see the rest of your items
- Start: pick a character, a weapon and a Danger level. B goes back. X continues
  a saved run. X on the Danger screen turns endless on or off
- Level-up: Y rerolls the four upgrades
- Menus: touch something to look at it, touch it again to choose it
- Or use the D-pad and A. In the shop, Y locks an offer, X bans an item for the
  rest of the run (8 bans) and X recycles a weapon you hold. X on the green
  "Wave" button turns endless on or off until wave 20

## Saving

The game saves by itself at the start of each wave and when a crate, level-up or
shop opens. Leaving in the middle of a wave means playing that wave again. There
is one saved run, and a new run replaces it. It's gone once you die or win.

Finish your run before you run `build.sh` with new settings or a new version: a
saved run only opens with the `data.pak` it was made with. Your best results stay.

## What isn't in

- The paid DLC content
- Co-op
- Unlocking things: everything is open from the start

Numbers come from your files, including hit sizes, attack timing and the size of
explosions. Rules that aren't in the files as data (how long a hit protects you,
how hard knockback pushes and so on) follow the in-game codex and the public
wiki, or are my own picks. Those are in `settings.ini`.

## Comparing with the PC game

`bash build.sh` also writes two files to `output`:

- `compare.html`: open it in a browser, pick a wave and Danger level, and hold it
  next to the PC game. It lists enemy health, prices, rarity chances, weapon
  speeds and more, with the same formulas as the 3DS version
- `unused.txt`: settings in your files that the 3DS version doesn't use. If the
  PC game gets an update, look here first

## Just the report

`bash check.sh` writes:

- `output/report.txt`: what was found, and what needs 3DS code
- `output/gamedata.json`: all the stats, items, enemies and waves

DLC files ship with the base game even if you don't own the DLC, so they are
left out unless you ask for one you own: `bash check.sh --dlc abyssal_terrors`

## Files

- `convert.py`: the program
- `builder.py`: the window of `SpudBuilder.exe`
- `converter/godot_text.py`: reads Godot's text files
- `converter/project.py`: finds files, fills in default values
- `converter/extract.py`: collects weapons, items, enemies and waves
- `converter/report.py`: writes the report
- `converter/image.py`: reads and shrinks art, writes 3DS textures
- `converter/sound.py`: shrinks sounds
- `converter/effects.py`: turns item, weapon and character effects into rules
- `converter/shapes.py`: reads hit sizes and attack timing from scenes
- `converter/shop.py`: reads shop odds and item groups
- `converter/pack.py`: builds `data.pak`
- `converter/compare.py`: makes `compare.html`
- `converter/unused.py`: finds settings the 3DS version ignores
- `app/source/pack.c`: reads `data.pak` on the 3DS
- `app/source/run.c`: stats, levels, shop, weapons and items
- `app/source/game.c`: the fighting
- `app/source/pets.c`: the pets
- `app/source/powers.c`: explosions, burning, turrets and other special effects
- `app/source/app.c`: which screen comes next, buttons and touch
- `app/source/view.c`, `view_world.c`: what goes on each screen
- `app/source/save.c`: the saved run and your best results
- `app/source/gfx_3ds.c`, `sound_3ds.c`, `music_3ds.c`, `main.c`: the 3DS-only parts
- `app/source/minimp3.h`: reads MP3 files. Public domain, from
  https://github.com/lieff/minimp3
- `tests.py`: self-checks with made-up data (`python3 tests.py`)
