HEAVILY AI ASSISTED.

## PATCH NOTES
* 1.0 - All base game content. Single player only. No progression.
* 1.1 - Added progression / achievements / unlocking items, characters, weapons.
* 1.2 - Added local co-op between 2 DS in close proximity. No internet required. Both
  players must be on the same version.

# Brotato to 3DS converter

Turns a decompiled copy of **your own** Brotato into data for a 3DS program.
Nothing from Brotato is stored in this tool.

## INSTALLATION

Required software: 
- GDRE Tools (Godot Reverse Engineering)

Installation: 
- Use GDRE Tools to decompile your steam installation
of brotato. After exporting, it will give you a folder 
literally titled "brotato" with all of brotatos assets 
and data. Do not modify this folder.
-- Drag your EXE of brotato into GDRE tools. Once it finishes,
  select "EXTRACT" which will create the "brotato" folder
- Run the installer from the releases page. Point it 
to your decompiled brotato folder. 
- The installer will output a folder titled "3ds". The 
contents go in your "3ds" folder on your 3ds SD card. 
- Install the .cia shortcut from the releases page. This 
is a shortcut only, it will only work once the contents of 
the "3ds" folder have been put on the SD card. 
- Launch the game from the home menu. It installs 
itself as "Spud"

- Updates require re-building the game again with newly 
released exe files.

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

## Unlocking things

Most characters, and some items and weapons, are locked until you do their
challenge, like in the PC game. Touch a dark shape on the character screen or in
the Collection to see what to do. New things show up from your next run on.

Each Danger level opens after a win on the one before, and endless after a win on
that same level. It doesn't matter with which character.

The lock in the corner of the start screen opens everything at once, and can
close it again. Your challenges are kept either way, in `unlocked.sav` on the SD
card. Wins from before this was added count too. The same menu can erase your
wins, challenges and saved run to start over.

## Co-op

Two 3DS systems close to each other can play a run together, without a router or
the internet. Both need the same Spud and `data.pak`. Choose **Co-op** on the start
screen, then **Host a game** on one and **Join a game** on the other.

You each pick a character, and the host picks the Danger level. Enemies are
stronger and there are more of them. You share materials and XP, but shop and level
up on your own, and the next part starts once you're both done. If you go down,
you're back in the next wave. If you both go down, the run is over.

A co-op run can't be saved, but wins and challenges count. If the connection ends,
you can finish the run alone. An old 3DS always uses low resolution in co-op.

## What isn't in

- The paid DLC content
- Co-op with more than two players

Numbers come from your files, including hit sizes, attack timing and the size of
explosions.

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
- `converter/goals.py`: reads the challenges that unlock things
- `converter/pack.py`: builds `data.pak`
- `converter/compare.py`: makes `compare.html`
- `converter/unused.py`: finds settings the 3DS version ignores
- `app/source/pack.c`: reads `data.pak` on the 3DS
- `app/source/run.c`: stats, levels, shop, weapons and items
- `app/source/goals.c`: counts what you do and unlocks things
- `app/source/game.c`: the fighting
- `app/source/pets.c`: the pets
- `app/source/powers.c`: explosions, burning, turrets and other special effects
- `app/source/coop.c`: keeps two systems on the same wave and swaps what you bought
- `app/source/lockstep.c`: swaps what both players press during a fight
- `app/source/link.c`: the wireless connection (3DS only)
- `app/source/helper.c`: a computer player for the two-player test
- `app/source/app.c`: which screen comes next, buttons and touch
- `app/source/view.c`, `view_world.c`: what goes on each screen
- `app/source/save.c`: the saved run and your best results
- `app/source/gfx_3ds.c`, `sound_3ds.c`, `music_3ds.c`, `main.c`: the 3DS-only parts
- `app/source/minimp3.h`: reads MP3 files. Public domain, from
  https://github.com/lieff/minimp3
- `tests.py`: self-checks with made-up data (`python3 tests.py`)
- `wireless-test/`: a separate small program that checks if two 3DS systems could
  play together (`bash wireless-test/build.sh`)
