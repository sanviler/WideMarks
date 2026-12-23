# WideMarks

<a href="https://recomplauncher.com/game/widemarks"><picture><source media="(prefers-color-scheme: dark)" srcset="https://recomplauncher.com/assets/press/launcher/badge-light.svg"><img alt="Get it on RecompLauncher" src="https://recomplauncher.com/assets/press/launcher/badge-dark.svg" height="48"></picture></a>

One application with native ports of two Amiga games by Acid Software, for Windows and Linux (macOS and Android are
open to the community):

- **Skidmarks** (1993, AGA version 1.06): *SkidMarks Recomp*;
- **Ultimate Super Skidmarks** (CD, 1997; the game on it is Super Skidmarks+): *Ultimate SuperSkidMarks Recomp*;
- later a track editor and online multiplayer for both games.

The ports do not emulate the games: the 68000 program of each game is **statically recompiled** to C and compiled
into native code on your computer. AmigaOS is replaced by a small C++ layer. The goal is a base for real improvements:
native widescreen, high resolutions, no frame cap, remastered graphics and sound, four players on one computer,
editors and network play.

**No file of the original games is included**, neither in this repository nor in the release packages: no program,
graphics, sounds, music, tracks or texts. Each game is made on your computer from **your own copy** of it, at its
first start (see below). The one thing drawn from the originals is the set of pixel-art car models of the SUPER
HI-RES race view (`games/*/assets/cars`): they were redrawn from the original car pictures, with cleaner tones and
new details. They will be removed, and offered separately, if the rights holders ask for it.

## Download and install

1. From the [Releases](../../releases) page download the zip for your system: Windows x64, Linux x64 or macOS.
2. Unpack it into a folder of its own where you can write (not `Program Files`): WideMarks keeps everything it
   makes there, in `games/`, and its settings in `widemarks.ini`.
3. Start `widemarks` (`widemarks.exe` on Windows). The launcher opens; choose a game: its first start asks for your
   files (see below).

To update, unpack the new zip over the old folder: your games stay, their code is made again at the next start
(a minute, the original files are not needed again).

## What you need

WideMarks asks for these files the first time a game is started from the launcher (a requester lists them again
before the folder is chosen). Only the files of the game itself are required; everything else is optional and has a
fallback.

### Required: your own copy of each game you want to play

| Game | Version / release it takes | Forms accepted (choose the folder that holds them) | Not supported |
|---|---|---|---|
| Skidmarks | **AGA version 1.06** (Acid Software, 1993) | the `data` folder of the WHDLoad install (`SkidMarks`, `gfx/`, `vehicles/`, `AGA/`, `TR0/`, `TR1/`); or a folder with the **five ADF disk images** (program disk, two AGA car disks, two track disks; standard 880 KB `.adf` files of any name) | the ECS/OCS version, versions other than 1.06 AGA, IPF / DMS / extended ADF images |
| Ultimate Super Skidmarks | **Ultimate Super Skidmarks CD** (Acid Software / Guildhall, 1997; the game on it is Super Skidmarks+, `skid2cd`) | an **image of the CD32 disc**: CHD, ISO or BIN/CUE (choose the folder the image is in, or the folder above it); or the folder `SuperSkidmarks+` of the CD (`skid2cd`, `Gfx/`, `Sfx/`, `Vehicles/`, `track/`); or the data folder of its WHDLoad install (`SuperSkidmarks+CD`) | Super Skidmarks on floppy disks (AGA or ECS), the Farmyard Edition and other releases |

The two games are independent: you can install one without the other. The program of each game is checked at the
first start: a different version is refused with a message.

### Optional, with what happens without it

| What | Where | What it is used for | Without it |
|---|---|---|---|
| **Kickstart ROM image** (3.1 or older preferred; plain 256 or 512 KB files of any name, or the encrypted Amiga Forever / Cloanto images with their `rom.key`) | in the folder of the game's files or one of its subfolders, at the first start | only the **topaz 8** font is read from it (the texts of the menus and of the launcher); the ROM is not copied and nothing else is read | WideMarks uses a font of its own in the same style. To use a ROM added later, delete `games/<game>/gamedata` and start the game again from your files |
| **A graphics card with Vulkan** (not a file) | - | the upscaler in `tools/realesrgan` makes the **remastered tracks** at the first start, needed by the SUPER HI-RES race view | the game uses the original track pictures and does not offer SUPER HI-RES (everything else is the same). A short check measures the card first: if the work would take long you choose PREPARE or SKIP, if it cannot be done you are told why |
| The other game | - | the remastered tracks are shared (`games/shared/tracks`): the second game finds those the first one made | each game makes its own; nothing is missing |

### Not needed

Workbench or AmigaOS disks, other fonts or libraries, WHDLoad itself, an emulator, the CD audio tracks, an internet
connection. The ports do not run AmigaOS: they replace the parts the games use.

## Starting

`widemarks` opens the launcher (below). Frontends and shortcuts can start a game directly, without it:

    widemarks --game skidmarks [--fullscreen] [--data <folder with your Skidmarks files>]
    widemarks --game ussm [--fullscreen] [--data <folder with your Ultimate Super Skidmarks files>]
    widemarks --list         the games
    widemarks --version

A game runs in a process and window of its own; when it ends the launcher comes back.

A frontend can also have the first start done without a window and without questions:

    widemarks --prepare --disc1=<ADF> --disc2=<ADF> --disc3=<ADF> --disc4=<ADF> --disc5=<ADF>
    widemarks --prepare --disc1=<WHDLoad data folder of Skidmarks>
    widemarks --prepare --ussm=<CD image or folder of Ultimate Super Skidmarks>
    widemarks --prepare      again after an update, for the games prepared before

`--prepare` is the first argument. The five disks go in any order; `--kickstart=<ROM file>` gives the topaz 8 font.
It prints its progress (`progress 0.5 <what it does>`) and, when a file cannot be used, `wrong-input <which> <why>`.
It ends with 0 when the games are ready, 1 when something failed and 2 when there was nothing to prepare. The
remastered tracks are made when the check of the graphics card says up to about 10 minutes; `--slow-tracks` makes
them on a slower card too. With the variable `RECOMPLAUNCHER_DATA` set to a folder, `games/`, `widemarks.ini` and the
screenshots are kept in that folder, with the messages of the games in `logs/`.

## The launcher

Started without arguments, WideMarks shows its launcher, dressed as the Workbench of AmigaOS 3.1 (its four colours
and, when a game found a Kickstart ROM at its first start, the topaz 8 font of that ROM). A large button for each
game, with a picture made at the game's first start from your own files (`games/<game>/launcher.png`: a track of
the game and its logo or title picture) and its name and version under it; TRACK EDITOR and MULTIPLAYER (coming
later), OPTIONS and QUIT. The depth gadget of the screen title bar minimises WideMarks, the X of the screen and the
close gadget of the window quit; the other gadgets and the scrollers are only scenery. Arrow keys, D-pad or stick
move, Enter / Space / A start, Esc / B close OPTIONS; with the mouse a button acts when released over it.

OPTIONS: **make the remastered tracks** of a game whose first start left them out (SKIP, no suitable graphics
card, or a failure): check the game and choose OK; they are made at its next start, after the check of the graphics
card. And **prepare a game again from the original files**. Check the games and choose OK: a requester tells that
the launcher restarts and that those games will need your original game files again (Restart / Cancel). After the
restart the copy of the files of those games (`games/<game>/gamedata`), the record of their install and the picture
of their button are gone: at its next start each game asks again for the folder of your original files, copies
them and is prepared again (the remastered tracks already made are kept). WideMarks keeps no other record of your
files: once a game is prepared the original files can be deleted, and they are needed again only in this case.
Writing `first_boot=1` in the section of the game in `widemarks.ini` (`[skidmarks]`, `[ussm]`) does the same at
the next start of the launcher or of the game; the flag then goes back to 0 by itself.

A game prepared from the launcher (its first start, or the first after an update or after `first_boot=1`) does
not start by itself: when the work is done the launcher comes back, with the game's picture on its button, and
the game is started from there. Started directly (`widemarks --game <game>`, frontends) it starts as before.

## First start of a game

The release package is a launcher. The first time a game is started from the launcher, everything happens inside
the launcher's window, in requesters drawn as AmigaOS 3.1 draws them: first what the game needs (the lists above),
then a file requester as the one of the Workbench (asl.library) to choose the folder with your files (drawers in
white, files in black so you can see what a drawer holds; Volumes lists the drives, Parent goes up, the Drawer
field takes a path written by hand), then the work with its progress bar. If the files cannot be used, a requester
says why and offers another folder. WideMarks then prepares the game on your computer (about a minute, up to a few
minutes on a slow machine; no internet needed), in `games/<game>` inside the WideMarks folder (`games/skidmarks`
for Skidmarks):

1. your files are copied into `gamedata`: from then on the originals are no longer needed;
2. the 68000 program is translated to C and compiled into a module (`skidcode.dll` / `.so` / `.dylib`) with the
   compiler in `tools/tcc` (TinyCC);
3. the track pictures are enlarged 4x with the upscaler in `tools/realesrgan` (needs a graphics card with Vulkan)
   into `games/shared/tracks`, a pool shared by the two games and named by the content of each track: Ultimate
   Super Skidmarks carries the 12 tracks of Skidmarks, so whichever game is prepared first makes them and the other
   finds them there (a track is enlarged once). Before the work starts, a check of a few seconds enlarges two small
   pieces of a track and estimates the time on your graphics card:
   - up to about 10 minutes: the tracks are made without asking;
   - longer: a requester shows the estimate, PREPARE makes them (the work can be stopped: the tracks already made
     are kept and the next start goes on from there), SKIP leaves them out;
   - not possible (no Vulkan, only a software Vulkan driver, or many hours): a requester tells why.

   The tracks are made one at a time with the time left on the progress bar; a run of the upscaler that stops
   answering is stopped and tried again with smaller tiles. Without every remastered track the games do not offer
   the SUPER HI-RES race view; OPTIONS of the launcher can make them later.

**Menu font (optional Kickstart ROM).** The games write their menus in the Amiga's own font, topaz 8, which lives in
the Kickstart ROM and cannot be shipped. If the folder you choose (or a subfolder of it) also holds a Kickstart ROM
image (any name; 256 or 512 KB, also the encrypted Amiga Forever / Cloanto images with their `rom.key`), the first
start takes topaz 8 from it into `topaz8.bin` (Kickstart 3.1 or older preferred, as the games ran on); the ROM itself
is not copied and nothing else is read from it. Without a ROM the menus use a font made for WideMarks in the same
style. The font chosen is written in `build/build.log`; to use a ROM added later, start the game's first start again
from your files (delete the game's `gamedata` folder).

`install.ini` records what was made; after an update the game code is made again from `gamedata`. The steps are
logged in `build/build.log`, the messages of the last game run in `last_run.log`. `wmbuild <folder> --selftest`
checks the compiler without game files. Keep the `games` folder to yourself: it is made from your copies of the games.

| System | Needs |
|---|---|
| Windows 10/11 x64 | nothing else (for the remastered tracks: a graphics card driver with Vulkan, which current drivers include) |
| Linux x64 | SDL2 (`libsdl2-2.0-0`) |
| macOS | SDL2 (`brew install sdl2`) and Apple's Command Line Tools (`xcode-select --install`, once): TinyCC does not support macOS. The package is not signed: remove the quarantine flag (`xattr -dr com.apple.quarantine widemarks`) |

## Skidmarks (SkidMarks Recomp)

### State (SkidMarks Recomp 0.9.5)

| Part | State |
|---|---|
| 68000 code | statically recompiled at the first start, checked block by block against a 68000 interpreter |
| AmigaOS (exec, dos, graphics, intuition, mathffp, mathtrans) | C++ |
| Race picture | native renderer, 16:9 at 1920x1080 inside, the track across the whole width; scroll and cars at a quarter of a pixel |
| RACE VIEW (main menu) | as in Ultimate SuperSkidMarks Recomp. 1 player: LO-RES / HI-RES / SUPER HI-RES; 2-4 players: SPLIT SCREEN / HI-RES / SUPER HI-RES. LO-RES and SPLIT SCREEN: the views that follow the cars, original graphics. HI-RES: the whole track on the screen for everybody, original graphics, cars at the scale of the track, the game's shadows softened and blended with the ground. SUPER HI-RES (offered when the first start made the remastered tracks): the same view with the tracks enlarged 4x at the first start and new pixel-art models of the four cars (made from the original pictures: clean tones, glass, tyres, rims, lights; the tilted pictures through a 3D proxy of each car), see-through shadows |
| Music | the game's module played by the port in high quality (interpolated, an equaliser and a place in the stereo mix per instrument, a little presence, a very short room) |
| Sound | each player's engine, screech and crashes on his side (players 1 and 3 left, 2 and 4 right; one player in the centre), in HI-RES and SUPER HI-RES every car's sounds where it is on the screen, gliding from left to right; beeps in the centre; engines and screeches for players 3 and 4; the game's samples with more presence and depth; the computer's cars heard as they come near |
| Menus | main menu, GAME OPTIONS and SELECT CAR redrawn in 16:9 pixel art (SELECT CAR with the game's own pictures of the cars); the mouse with a pointer of its own in the main menu, SELECT CAR and GAME OPTIONS; the other pages are still 4:3 |
| Players | 1-4 on one computer: 1 player the whole picture, 2 players two halves side by side, 3-4 players four quarters; every player's engine is heard |
| Blitter, sound (custom chips) | still a chipset model at 50 Hz |
| Game speed | the CPU of the game is not limited to a 7 MHz 68000: one pass of the race loop per frame, loading in a moment |
| Serial link / modem play | not available (network play will replace it) |

Not done yet in Skidmarks: car choice and standings for players 3 and 4, race data panels and map with 3-4 players, track editor,
network play.

### Playing Skidmarks

Everything is set in the main menu: human players (1-4), a controller for each
player (every controller found by the system, or the keyboard), track set (the tracks of the first or second track disk), race view (see above), display (window, or fullscreen:
the default, a borderless window as large as the desktop), resolution (in a window: 1280x720, 1600x900 or 1920x1080,
those smaller than the desktop; fullscreen uses the desktop resolution), music and effects volumes, quit. There is no separate options panel: in the game every key,
Escape included, belongs to the game.

| Key | |
|---|---|
| controller of player 1 only | menus (main menu and the pages of the game): move, A / fire = choose, B / brake = back; with the keyboard also Enter, Space, Escape |
| mouse | main menu, SELECT CAR, GAME OPTIONS: point at an entry; left button = choose / next value (SELECT CAR: next car), right button = previous value (SELECT CAR: next colour), elsewhere back |
| arrow keys, Right Ctrl, Right Shift | the keyboard as a controller: directions, fire (accelerate), brake (back in the menus); never keys of the game |
| game controller | stick or d-pad, A = fire, B = brake (back on the pages of the game) |
| Escape, F10 | in a race: leave the race, race again (keys of the original game) |
| P, Start (controller) | pause / resume the race |
| Insert | technical overlay: frames per second, video and audio drivers, display mode (off at start) |
| F12 | screenshot |

Performance check: start `widemarks --game skidmarks --benchmark` and start a race; after 40 seconds `benchmark.txt`
next to the executable has the results for LO-RES and SUPER HI-RES.

Player 1 plays on port 2, as on the Amiga.

Settings without a menu entry, in the `[skidmarks]` section of `widemarks.ini` next to the executable:

| Key | Values |
|---|---|
| `menu_bands` | side bands of the menus: `dark` (default), `grid`, `black` |
| `menu_style` | look of the menu letters and logos (pixel art): `classic` (default), `modern`, `arcade` |

## Ultimate Super Skidmarks (Ultimate SuperSkidMarks Recomp)

Version 0.7 (now 0.7.9): Super Skidmarks+ (the game the Ultimate Super Skidmarks CD starts), with 16:9 menus and
races in widescreen: the pages of the original drawn again, LO-RES, HI-RES, SUPER HI-RES and split screen,
championships, up to four players, remastered music and sound. Changes for a PC:

- The menus are drawn again in 16:9 (the game runs its own pages; the port shows them with its own look). Main menu:

  | | | | |
  |---|---|---|---|
  | START MATCH RACE | START CHAMPIONSHIP | LAPS | NORMAL / REVERSE DIRECTION |
  | SETUP PLAYERS | SELECT CARS | LO-RES / HI-RES / SUPER HI-RES | MUSIC / FX / MUSIC+FX / SILENCE |
  | README | RESOLUTION | FULLSCREEN / WINDOW | EXIT |

  FULLSCREEN (the default) is a borderless window as large as the desktop; RESOLUTION: in a window 1016x572,
  1524x858 or 2032x1144 (16:9; only those smaller than the desktop), DESKTOP in fullscreen. README (or F1) opens the
  README page of the game. Left button = next, right button = previous. No display modes for a serial link.
- Races in 16:9: the port draws the race itself from the game's data (the whole track and every car), so the view
  is wider than the Amiga's. The race display (third button of the second row):
  - 1 player: LO-RES (the view follows the car), HI-RES or SUPER HI-RES.
  - 2-4 players: SPLIT SCREEN (LO-RES: two players side by side, three and four in a 2 x 2 grid, 1UP and 3UP left,
    2UP and 4UP right, every view following its player's car), HI-RES or SUPER HI-RES.
  - HI-RES, for any number of players: one still view of the whole track (only 4 pixels cut at each side), the same
    for everybody. The single screen modes of the original, where the leading car drags the others, are gone.
  - SUPER HI-RES (offered when the first start made the remastered tracks): HI-RES drawn at the resolution of the screen with the tracks enlarged 4x at the first start (see
    above) and our new pixel-art cars, the skid marks and the texts the game paints on the track laid over with
    smooth edges.

  LO-RES, SPLIT SCREEN and HI-RES show the original pictures. Player n drives car n of SETUP PLAYERS. With 3 and 4
  players the countdown beeps are played by the port: the four sound channels of the Amiga carry the engines.
- The original cars are shown as the TV of a CD32 did: the checkerboard of their bodies and shadows melts into one
  shade (in LO-RES and SPLIT SCREEN races, on SELECT CARS and on the leaderboard; the game's data are untouched).
- Track selection: the thumbnails of the enlarged tracks, fading in (read when the game starts).
- Insert: technical overlay (frames per second, time of a frame, CPU use, memory, video and audio drivers, display).
- START MATCH RACE always opens the track selection. Track selection: PREVIOUS PAGE / NEXT PAGE go through the 24
  tracks, six per page; loading a race shows "LOADING TRACK #X" (1-12 Skidmarks, 13-24 Super Skidmarks), without
  the CANCEL button of the original (Esc still stops the loading).
- Esc goes back on every page. In a race it stops the race and shows its leaderboard, from where you race again,
  change track, cars, or leave (Esc again: main menu, or SELECT CHAMPIONSHIP).
- SELECT CARS: RANDOM (was HDINSTALL) gives every player a car at random (the colours stay); SAME CAR / DIFF CAR as
  in the original.
- Mouse: an Amiga mouse, as in the original. The window holds it while the game runs (Alt+Tab frees it); the pointer
  stays in the box of the menu, the paddles under the menu go on moving with the mouse and stop at the edges of the
  picture. Left button = next value, right button = previous value (cars, colours, controls, every choice).
- Controllers, in the order your system lists them: JOYSTICK 1, JOYSTICK 2, JOYSTICK 3, JOYSTICK 4 of the game
  (A = accelerate and next value, B = brake in the race, previous value on a button with several values (colours,
  cars, controls, laps...) and back on the other pages, X = horn). P or Start pauses the race. SETUP PLAYERS offers only the controllers that are connected, and COMPUTER. JOYSTICK 2
  shares the mouse port: it takes it over when you use it, the mouse takes it back when it moves.
  For tests, `debug_players=on` in the `[ussm]` section of `widemarks.ini` (or `--debug-players`) adds DEBUG 1 and
  DEBUG 2 (JOYSTICK 3 and 4 without a controller; keys 1 and 2 accelerate) to the controls of SETUP PLAYERS: with
  ARROW KEYS and the controllers found (no KEYPAD), races with up to 4 humans start.
- Vehicles: SELECT CARS offers the 27 cars with a remastered model (the 9 of the game and 18 extras of the CD). The
  flying ones (Chopper, Helicopter, Jet, Ufo, X-Wing) are in reserve: `reserve_vehicles=on` in the `[ussm]` section of
  `widemarks.ini` offers them too. The other extras of the CD are not offered (their files are left as they are).
- Keyboard, for one player: ARROW KEYS (left/right steer, up or Right Ctrl accelerate, down or Right Shift brake) or
  KEYPAD (4/6 steer, 8 or Right Ctrl accelerate, 5 or Right Shift brake); horn: the key left of Right Shift ("-" on
  an Italian keyboard, "/" on an English one) or keypad 0. Without controllers the first player gets ARROW KEYS.
- Alt+Enter: window / fullscreen; F12: screenshot. `[ussm]` in `widemarks.ini`: `display` (`fullscreen`,
  `window`), `window_size`.

- Sound: the game's music played by the port in high quality; each player's engine, screech (with the pitch of
  the surface: dirt, asphalt, ice) and crashes on his side of the stereo, in HI-RES and SUPER HI-RES where his car
  is on the screen; the countdown beeps of 3-4 players played by the port.
- Nothing is saved: as in the original, a championship ends when the game closes.

## Building

Requirements: CMake 3.20+, a C++20 compiler and SDL2 (Linux: `libsdl2-dev`; Windows: vcpkg installs it). No game
files are needed to build WideMarks. Python 3 for the packaging scripts.

Windows (Visual Studio 2022 + vcpkg):

    cmake --preset windows-vcpkg
    cmake --build --preset release

Linux / macOS:

    cmake --preset linux
    cmake --build --preset linux

To run a build, put TinyCC in `tools/tcc` next to the executable (or let it use gcc/clang from the system, or set
`WM_CC`). `scripts/fetch_tools.py` and `scripts/package.py` make the same zips as the release workflow.

The repository:

| Folder | |
|---|---|
| `app/` | the menu of WideMarks and the command line |
| `common/` | code with nothing of a game inside, for every game: the amigacore nucleus (`core/`), the recompiler (`recomp/`), the first start (`build/`: compiler, modules, upscaler), settings and paths (`os/`), pixel art and fonts (`ui/`), audio filters (`audio/`), controllers (`input/`) |
| `games/skidmarks/` | SkidMarks Recomp: the game (`src/sk/`), our car models of SUPER HI-RES (`assets/cars`), its developer tools (`tools/`) |
| `games/ussm/` | Ultimate SuperSkidMarks Recomp: the game (`src/us/`), its developer tools (`tools/`) |
| `tools/` | `wmbuild` (the first start without a window), `wmrecompile` |

A file is in `common/` only if every game uses it (or certainly will); the CHANGELOG says what moves there.

Developer tools of Skidmarks (`-DSK_BUILD_TOOLS=ON -DSK_GAME_DATA=<your files>`, `-DWM_APP=OFF` to skip SDL; need
Python 3): `skrun` (the original code on the reference interpreter), `skstatic` (the recompiled code without a window),
`skverify` (runs every recompiled block next to the interpreter and compares registers, flags and memory),
`wmrecompile` (the C++ recompiler alone). Their generated code stays in the build folder (`build/gen`): it is
a translation of the original program, never commit or distribute it. Their environment variables are `SK_*` (the
`GM_*` names of Gripmarks still work). Ultimate Super Skidmarks has the same tools (`-DUS_BUILD_TOOLS=ON
-DUS_GAME_DATA=<your SuperSkidmarks+ folder>`): `usrun`, `usstatic`, `usverify`, `usimage`, variables `US_*`.

## Roadmap

- Online multiplayer for both games (a separate project, coming later), with a lobby for each game.
- Track editor, custom tracks and a championship builder.
- Skidmarks: car choice and standings for players 3 and 4, race data panels and map with 3-4 players, the remaining
  4:3 pages.
- Ultimate Super Skidmarks: the flying vehicles in reserve (shadows, rotors, their own sounds) or their removal.
- macOS and Android builds: open to the community.

## Licence and credits

WideMarks is free software, GPL-3.0-or-later (see `LICENSE`): you may share and change it under its terms. By Lorenzo
Castelletta, made largely with the help of AI.

Skidmarks, Super Skidmarks and Ultimate Super Skidmarks are (c) Acid Software; Ultimate Super Skidmarks was
published by Guildhall. Names and trademarks belong to their owners. This project is not affiliated with them, has
no rights on the original games and includes none of their files; you need your own copy to play. The SUPER HI-RES
car models are redrawn from the original car pictures (see the top of this page).

Third-party software in the packages (TinyCC, Real-ESRGAN), linked into WideMarks (libchdr and its libraries, SDL2)
and in the developer tools (Moira): see [THIRD_PARTY.md](THIRD_PARTY.md).
