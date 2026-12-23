# Changelog

WideMarks has its own version; each game in it has one too. Before WideMarks, SkidMarks Recomp was the separate
project Gripmarks (0.1.0-0.7.1, history below).

## Next version

- `widemarks --prepare`: the first start of a game without a window and without questions, for frontends (README).
- RecompLauncher (`recomplauncher.json`): it asks for your files, prepares the game and has the main options of both
  games. Started from it, WideMarks keeps `games/` and `widemarks.ini` in the data folder of the launcher (`recompdata`)
  instead of beside the program. If you already played it there, choose your files once more, or move `games` and
  `widemarks.ini` into `recompdata`. Started in any other way nothing changes.
- Windows: game files in a folder with letters outside the system's own alphabet are found.

## WideMarks 0.4.7 (2026-12-12)

- First start on a weak graphics card: before the long work, a short check enlarges two small pieces of a track with
  the upscaler and measures the graphics card (its name is in `build/build.log`). Up to 10 minutes estimated for the
  remastered tracks: they are made without asking. Longer: a requester tells the estimate and offers PREPARE or
  SKIP. No graphics card for it (no Vulkan, only a software Vulkan driver, a test picture not back in two minutes,
  or more than 4 hours): a requester tells why and the tracks are left out.
- The remastered tracks are made one at a time, each saved as soon as it is ready (an interrupted first start keeps
  them), with the time left on the progress bar. Every run of the upscaler has a watchdog: a run that does not end
  in time is stopped and tried again with small tiles; a second failure leaves the tracks out.
- Without every remastered track SUPER HI-RES is not offered in either game (the race view goes LO-RES / SPLIT
  SCREEN <-> HI-RES; a saved SUPER HI-RES starts as HI-RES).
- OPTIONS of the launcher: "Make the remastered tracks (SUPER HI-RES)" for a game whose tracks were left out or
  failed; they are made at its next start, after the same check.
- A game started directly (`--game`) asks the same question in a message box; `wmbuild` prepares on a slow card and
  leaves the tracks out on an unsuited one.

### Ultimate SuperSkidMarks Recomp 0.7.9
- SUPER HI-RES only with all 24 remastered tracks; without them the thumbnails of the track selection and the
  picture under the menus are the original ones.

### SkidMarks Recomp 0.9.5
- SUPER HI-RES only with all 12 remastered tracks.

## WideMarks 0.4.6 (2026-12-01)

- Nothing the games write is saved any more. A file the original program writes stays in memory (like a RAM disk)
  until the game closes, so the game can read back what it has just written; nothing goes to disk and nothing
  written by an earlier session is read: every start reads only the game's own files (`games/<game>/gamedata`).
  This is needed for network play, where every player must start from the same data. Files saved by earlier
  versions in `games/<game>` are simply ignored (delete them by hand if you like).
- Developer tools (skrun, skverify, usrun, usverify) no longer write into `/tmp/*_saves`.

### Ultimate SuperSkidMarks Recomp 0.7.8
- No saved files (see above): championships end when the game closes, as in the original.

### SkidMarks Recomp 0.9.4
- No saved files (see above): `skid.defaults` (SAVE DEFAULTS of the original) is kept only in memory, and taking
  over an old Gripmarks installation no longer copies its `skid.defaults`.

## WideMarks 0.4.5 (2026-12-01)

### Ultimate SuperSkidMarks Recomp 0.7.7
- HI-RES and SUPER HI-RES: each player's sounds (engine, crashes, horn and tyre screech) come from where his car is
  on the screen: a car on the left is heard in the left channel, on the right in the right one, and the sound
  follows the car smoothly as it crosses the track (before: players 1 and 3 always on the left, 2 and 4 on the
  right, one player in the centre). LO-RES and SPLIT SCREEN are unchanged.

### SkidMarks Recomp 0.9.3
- HI-RES and SUPER HI-RES: the engines, screeches and crashes of every car come from where the car is on the
  screen, gliding with it from one channel to the other (the computer's cars are still heard only near a player).
  LO-RES and SPLIT SCREEN are unchanged.

## WideMarks 0.4.4 (2026-11-30)

- OPTIONS of the launcher, "Prepare again from the original files": OK with a game checked opens a requester (the
  launcher restarts, the game will need the original files again; Restart / Cancel); the close gadget, Esc and B
  close OPTIONS without changing anything. After the restart the game's copy of the files (`gamedata`), its
  `install.ini` and its launcher picture are removed: its button shows no picture and at its next start it asks
  again for the folder of the original files. Before, `first_boot=1` only made the game code again from the copy
  already in `games/<game>`, without asking for the files. `first_boot=1` written by hand does the same.

### Ultimate SuperSkidMarks Recomp 0.7.6
- Track selection: the six remastered thumbnails are there as soon as the page opens, and change at once with
  PREVIOUS PAGE / NEXT PAGE (the tracks of a page are known from the file of tracks the game reads, before it
  decrunches its own thumbnails one by one); no more fade out and in, no empty cells.
- LO-RES and SPLIT SCREEN: the cars' shadows are the game's own checkerboard again (the ground seen through it),
  only the cars are melted as a TV.
- The pong under the menus: while a page loads a track (GET READY TO RACE!, DECRUNCHING...) and whenever the game's
  pong is black or of one colour, the pong last shown stays (before: the game clears and decrunches the next track
  into the memory the pong shows: black kerbs, a black picture or a wrong piece of track). A black pong is never
  taken for a place of the track, and a colour of the track not seen in the samples is drawn from the remastered
  track (white kerbs no longer turned black).
- When player 1 has finished the race: button 2 of his controller (brake) is Esc (the leaderboard), button 3 (the
  horn) or F10 is "race again" (Esc, then RACE AGAIN of the leaderboard of a match race); only a new press.

### SkidMarks Recomp 0.9.2
- QUIT GAME? and START ANYWAY? answer the mouse: the pointer over YES or NO chooses it, the left button confirms
  it, the right button is NO.
- SELECT CAR: the large frame is empty and black until the game shows a car in it, as in the AGA original (no
  more blue blueprint inside).
- When a race is over (the cars drive to their places) button 2 of player 1's controller (brake) is Esc (the
  standings) and button 3 (the horn, which Skidmarks does not have) is F10 (the race again); only a new press.

## WideMarks 0.4.3 (2026-11-29)

- Assets no longer used are out of the repository and of the release: the old remastered car sheets of SkidMarks
  Recomp (`assets/skidmarks/remastered`) and the full-size car models of Ultimate SuperSkidMarks Recomp (only the
  half-size ones are used; the reserve vehicles keep theirs). The code that read the old sheets is gone too.

### Ultimate SuperSkidMarks Recomp 0.7.5
- Version of this release (the changes of 0.7.0 are under WideMarks 0.4.1); only the full-size car models are gone.

### SkidMarks Recomp 0.9.1
- No more REMASTERED MODE (and no more End): as in Ultimate SuperSkidMarks Recomp, the menus are always the 16:9
  ones, the sound always the remastered one, and a new item of the main menu, RACE VIEW, chooses the race:
  1 player LO-RES / HI-RES / SUPER HI-RES, 2-4 players SPLIT SCREEN / HI-RES / SUPER HI-RES (`race_view` in the
  `[skidmarks]` section of `widemarks.ini`: lores, hires, superhires).
  - LO-RES and SPLIT SCREEN: as before with the original graphics (the views follow the cars).
  - HI-RES: the whole track across the screen for every number of players (a few empty pixels cut at the sides,
    black bands above and below, the game's text lines under the track); every car at the scale of the track, its
    shadow (the game's own, which follows the ground in jumps) closed, softened and blended with the ground.
  - SUPER HI-RES: the same view with the tracks enlarged 4x at the first start and new models of the four cars;
    see-through shadows, as in Ultimate.
- New car models (`assets/skidmarks/cars`): Porsche, Camaro, pick-up and buggy made from the original pictures at
  their resolution as the models of Ultimate (clean tones instead of the chequers, a 5-tone paint coloured with each
  player's colour, glass with a lighter edge and streaks, tyres, grey rims, lights); the tilted pictures checked
  against a 3D proxy of each car (glass, engine, wheels; paint of the original that the 2D rules had turned into a
  rim given back).
- SELECT CAR shows the game's own pictures of the cars, whole with their light blue background (cutting the
  background out made holes: the glass of the cars is the same light blue). The old remastered car sheets
  (`assets/skidmarks/remastered`) are not used any more.
- DISPLAY MODE: WINDOW / FULLSCREEN; FULLSCREEN is a borderless window over the desktop, as in Ultimate
  SuperSkidMarks Recomp (BORDERLESS WINDOW is gone; `display=borderless` in the ini is read as fullscreen).
- The mouse in the menus, with the pointer of Ultimate (gone from the loading of a track on, and as soon as the
  keyboard or a controller is used in a menu). Main menu: the entry under the pointer is chosen; left button =
  choose / next value, right button = previous value. SELECT CAR and GAME OPTIONS: the game's selection follows the
  pointer; left button = fire (SELECT CAR: the next car; OK: done) or the next value of an option, right button =
  the next colour of a car / the previous value of an option, elsewhere back.
- The wheels of the new models turn (three pictures: a spoke mark on the rims and the tread of the tyres move by a
  third of a turn). Review of the models: the radiator of the Camaro and of the pick-up and the bars of the
  pick-up's bed are no longer glass, the buggy has no glass, the rims of the pick-up (yellow in the original pictures)
  are grey everywhere.
- No sound effects once the race is over (the engines looping while the cars drive to their places, and on the
  pages after it): only the music. The end is the game's own race state (no longer the start of its music); F10
  (race again) brings the sounds back.
- HI-RES and SUPER HI-RES with 3 and 4 players (the grid of views was taken before the whole track).

## WideMarks 0.4.1 (2026-11-29)

- The first start of a game now happens inside the launcher window, in requesters drawn as AmigaOS 3.1 draws them,
  over the launcher (shown as an inactive window): first what the game needs (the versions and forms of the game
  files that are required, what is optional - a Kickstart ROM for the topaz 8 font, a Vulkan graphics card for the
  remastered tracks - and what happens without it, what is not needed), then a file requester like the one of the
  Workbench (asl.library) to choose the folder (drawers in white, files in black, Volumes, Parent, a Drawer field to
  write a path), the copy of the files and the work of the first start with a progress bar. Errors are shown in a
  requester, with the choice of another folder. No more system message boxes or folder dialog in the launcher, no
  second window.
- README: a section "What you need" (required, optional with its fallback, not needed).
- An icon for `widemarks.exe` (a pixel-art W in the colours of the racing livery of the menus of Ultimate Super
  Skidmarks, 16 to 256 pixels); on Windows every window of WideMarks, games included, shows it.

### Ultimate SuperSkidMarks Recomp 0.7.0
- Menus: a picture of our own under the pong in place of the game's picture of the four cars: a racing livery in
  pixel art (240 x 144, 16 colours, ordered dither) with the title "Super Skidmarks +" drawn again; the ball and the
  paddles are the game's, the fades of the game's picture are followed. After a race the pong still shows a piece of
  the last track.
- The pong sits in a recessed frame (top and sides), a little smaller inside the same area: the menu panel and the
  side bands start where they did.
- The REMASTERED side bands move: each letter waves up and down in turn, and a red and a cyan copy of the text
  shake behind it (glitch). Same font and colours as before.
- First start in the launcher window: `--prepare` (no window, progress for the launcher); the requirements of the
  first start (required, optional with its fallback, not needed) also in the message of a game started directly.

### SkidMarks Recomp 0.8.11
- First start in the launcher window: `--prepare` (no window, progress for the launcher); the requirements of the
  first start in the message of a game started directly.

## WideMarks 0.4.0 (2026-11-29)

- New launcher, dressed as the Workbench of AmigaOS 3.1: screen title bar "WIDEMARKS 0.4.0 LAUNCHER" (depth gadget =
  minimise, X = quit), a Workbench window (its close gadget quits; scrollers, zoom, depth and size gadgets are
  scenery), only the four colours of the Workbench 3.1, the topaz 8 font of the player's Kickstart ROM (our own
  font without one). A large square button for each game with a picture made from the player's files at the first
  start of the game (`games/<game>/launcher.png`: a remastered track, the original one without the pool, with the
  logo of Skidmarks or the title picture of Super Skidmarks+) and "<game> Recomp <version>" under it; buttons TRACK
  EDITOR and MULTIPLAYER (coming later, ghosted as Intuition does), OPTIONS, QUIT. Buttons act on release, as on
  the Workbench.
- OPTIONS no longer chooses the folders of the game files (they are chosen only at the very first start). It now
  prepares a game again at its next start: `first_boot=1` in the game's section of `widemarks.ini` (also by hand),
  taken once by the game (install.ini set aside as install.ini.old, flag back to 0).
- The first start pages of both games have the same Workbench look.
- A game prepared from the launcher no longer starts by itself at the end of its first start: the launcher comes
  back with the game ready on its button ("<game> Recomp <version> is ready" in the window title). Started
  directly (`--game`, frontends) the game still starts after its first start.
- Kickstart ROM font: topaz 8 is now found in real ROMs too (the check of the font node type failed on Kickstart
  3.1 40.68, where the type is not yet NT_FONT in the image). The fallback font has a real comma.

### Ultimate SuperSkidMarks Recomp 0.6.9
- The picture of its launcher button, made at the first start (or when missing) from the player's files; first
  start page in the Workbench look; `first_boot=1`.
- README FILES: the page is shown in place of the pong, in topaz 8 at 58 columns as the original reader, with a
  scroll bar (mouse wheel, Page Up/Down, the bar dragged; a click or fire on the button of the page shown = its
  next screenful). ABOUT ACID and EXTRA INFO are the game's own texts, read from the player's `Gfx/crash4.iff` with
  the changes of the port (typos, controls of the port, no notes on the serial link, keypad and joystick adaptor,
  the port in the credits); the third page, ABOUT X86-64 PORTING (ABOUT BLITZ2 on the CD), is ours. A page is
  always shown, its button highlighted.
- SUPER HI-RES model of the Truck Cab made again with a 3D map of its own (a tractor: tall cab over the front axle,
  flat windscreen, exhaust stacks, two rear axles; before, the Truck's pick-up): its windscreen is glass in many more
  frames (frames without any glass: 10 of 800, were 30).

### SkidMarks Recomp 0.8.10
- The picture of its launcher button, made at the first start (or when missing) from the player's files; first
  start page in the Workbench look; `first_boot=1`.

## WideMarks 0.3.1 (2026-11-25)

- The first start of each game (the game made for this computer) is shown in a window like the menu of WideMarks:
  same size, same layout, the picture filling the window (before, Ultimate Super Skidmarks had bars at the sides
  and Skidmarks a larger window with another layout).

### Ultimate SuperSkidMarks Recomp 0.6.8
- SUPER HI-RES models: Land Rover (with the spare wheel on the bonnet), Truck Cab, Ducato, Micro Machine, Ciospa,
  GoKart, Dragster, Motorbike and Tank made again with a 3D map of their parts, as the other cars, so that glass,
  tyres and engines stay where they belong on the slopes too.

### Ultimate SuperSkidMarks Recomp 0.6.7
- SUPER HI-RES models: no glass on the vehicles that have none (Ciospa, Cow, Dragster, F1, GoKart, Midget,
  Motorbike, Tank: their dark parts are a cockpit or metal now); BigFoot's windows no longer run over the rear
  wheels (the cab of its 3D map is as wide as the body, the wheels wider). F1: the rear wing is white. Porsche: the
  rear spoiler is black, never glass. Truck: the bed is body, not glass. Mini: the rear number plate is a plate.

### Ultimate SuperSkidMarks Recomp 0.6.6
- SELECT CARS offers the 27 cars with a remastered model. The flying vehicles (Chopper, Helicopter, Jet, Ufo, X-Wing)
  are in reserve, offered only with `reserve_vehicles=on` in `widemarks.ini`; the other 29 extras of the CD are left
  out (their files are not touched).

### Ultimate SuperSkidMarks Recomp 0.6.5
- Music: no more stops and jumps between pages, above all while the track of the race loads. To load from disk the
  game takes its music player off the vertical blank for about half a second (on a real CD much longer); the port
  now goes on with the tune by itself meanwhile and stays in step with the game afterwards.
- SUPER HI-RES: remastered pictures for four more vehicles chosen among the other extras: Land Rover, Dragster,
  Micro Machine (mmachine) and Truck Cab.

### Ultimate SuperSkidMarks Recomp 0.6.4
- SUPER HI-RES: remastered pictures also for ten more vehicles of Super Skidmarks+ (Chopper, Ciospa, Ducato, GoKart,
  Helicopter, Jet, Motorbike, Tank, Ufo, X-Wing), made from the original pictures like the others (the Jet's silver
  body and the Motorbike's rider in their own colours).

### Ultimate SuperSkidMarks Recomp 0.6.3
- Sound of the race as in SkidMarks Recomp: each player's car (engine, crashes, horn) on his side of the stereo
  picture, players 1 and 3 on the left, 2 and 4 on the right, one player in the centre (the game puts every sound
  on the Amiga's fixed sides: with one player the whole car was on the left). The countdown beeps in the centre.
- One tyre screech per player instead of the shared one, on his side, with the game's envelope for his car alone
  and the pitch of the surface; also with 4 players, where the game has no screech at all.

### Ultimate SuperSkidMarks Recomp 0.6.2
- Tyre screech with the pitch of the track's surface, as in Skidmarks: the game's own screech, unchanged on tarmac,
  lower on dirt and higher on ice (the ratios Skidmarks uses: 480/200 and 130/200 of the tarmac period). The game
  plays one screech for every track; the port recognises the track of the race and plays the same sample, with the
  game's volume and place in the stereo picture, at the period of its surface. Tarmac: tracks 1.1, 2.2, 2.5, 3.2,
  3.3, 3.5, 4.1, 4.3, 4.6; dirt: 1.3, 1.4, 1.5, 2.1, 2.3, 2.4, 3.1, 3.4, 3.6, 4.2, 4.4; ice (snow): 1.2, 1.6, 2.6,
  4.5 (page.track of the track selection).

### Ultimate SuperSkidMarks Recomp 0.6.1
- Music remastered, as in SkidMarks Recomp: the game's own tune (its samples and notes) played by the port with
  interpolation instead of Paula's steps, each instrument with its own equaliser and place in the stereo picture
  (kick and basses in the centre, hi-hats, guitar, acid lines and loops on the two sides), a little presence and a
  very short room. The port follows the game's player, so the music starts, stops and changes exactly as in the
  original; the sound effects are unchanged.
- Main menu: in FULLSCREEN the resolution button shows the resolution of the desktop (for example 2560 X 1440) and
  is switched off (it cannot be chosen with the mouse, the keys or a controller); in WINDOW it offers the window
  sizes as before.

### Ultimate SuperSkidMarks Recomp 0.6.0
- The first start also takes an image of the CD32 disc: CHD, ISO or BIN/CUE (choose the folder it is in, or a folder
  above it). The files of the game are read from the image and copied as from the CD; afterwards the image is no
  longer needed. CHD images are read with libchdr (BSD 3-Clause, built into WideMarks: see THIRD_PARTY.md).

### Ultimate SuperSkidMarks Recomp 0.5.5
- START MATCH RACE: the change of page fades out and in like the others (while the game loads the track names it
  has no menu for a moment: the picture stopped, then went black at once).
- README: the new page is no longer seen for a moment before the fade (the game draws it before fading out: a new
  page is now taken only after the dark of the fade).
- LOADING TRACK: only "GET READY TO RACE!" in the middle of the box, at the size of the titles.

### Ultimate SuperSkidMarks Recomp 0.5.4
- Leaderboards: the BEST time of the computer's cars is shown again (the game writes it in another font of its own,
  which the port could not read: it is now copied as a picture, at its place in the row).

### Ultimate SuperSkidMarks Recomp 0.5.3
- Changes of page: the soft fade out and in now happens with the keys and controllers too (the menus were not
  drawn while the game's page was dark, the new page appeared at once). Between pages that keep the pong only the
  menu area fades, as in the original: the pong and the side bands stay as they are.
- Keys and controllers: left and right stay on the row (SELECT CARS from OK to CLASSIC, the track selection from
  NEXT PAGE to CANCEL), and at the end of a row nothing moves; up and down prefer the places straight above or
  below.
- Return and Enter draw the chosen button pressed, as the mouse and the controllers do.
- SELECT CARS: every car at the scale of the original (small vehicles stay small); only a car too large for its
  cell is made smaller, smoothly, by the amount needed.
- No key hints on the pages any more (title bar, bottom line, README pages); the main menu shows the game's name in
  the middle of its title bar. Buttons without the dark pixel in their corners.
- LOADING TRACK: the title and the game's lines (TRACK FILE, CAR FILE) in the middle of the big box.

### Ultimate SuperSkidMarks Recomp 0.5.2
- Leaderboards (match race and championship): each row shows its own car again. The cars of the page are matched
  to their rows by sprite, every frame (before, read once while the game was still placing them: wrong colours,
  and a row without a car).
- HI-RES and SUPER HI-RES: the PLAYER and position tags no longer vanish, turn black or see-through now and then
  (a tag touching the car was taken for the car, a shadow alone was taken for a tag, a tag not found became shadow).
- SELECT CARS: the cars are the game's own pictures, unfiltered, all at one scale (the vehicles keep their sizes
  against each other; before, each was enlarged to fill its box).

### Ultimate SuperSkidMarks Recomp 0.5.1
- Menus: a new look with the colours of the original menus ($CAA, $555 text, white and black bevels, a few more
  shades); the dark one is still there (`menu_theme=carbon` in `[ussm]` of `widemarks.ini`).
- Changes of page follow the game's own fade (out, then in): the new page is shown only once the game has built it
  (before, its first frames showed placeholder names, YELLOW and the cars of the previous page). After a race the
  race stays on the screen until the leaderboard is ready (a frame of the original leaderboard was seen).
- SELECT CARS: the cars are the pictures of their vehicles read from your copy (the same as the leaderboard):
  whole (some were cut by the box of the game) and without the shape of the old pointer over them.
- README FILES: ABOUT ACID, EXTRA INFO and ABOUT BLITZ2 did nothing (the CD has no texts for them): they open pages
  of the port (click, Esc or B closes them).
- Arrows on the menus move the choice in the 16:9 layout, as a controller does.
- HI-RES and SUPER HI-RES: the PLAYER tags are drawn over every car (a car passing over a tag hid it).
- SUPER HI-RES: the shadows of the cars, as the game draws them in HI-RES (the HI-RES sprites have every other row
  of the vehicle's picture: the shadow was never found), as one soft see-through shape that darkens the ground.

### Ultimate SuperSkidMarks Recomp 0.5.0
A simpler game: no more CLASSIC / REMASTERED switch.
- Three race displays instead: LO-RES (SPLIT SCREEN with 2-4 players), HI-RES and SUPER HI-RES. The first two are
  the original pictures (widescreen and split screen as before), SUPER HI-RES is HI-RES at the resolution of the
  screen with the enlarged tracks and the new pixel-art cars (their HI-RES size). The button of the main menu goes
  through the three, the right button backwards.
- Only the 16:9 menus. SELECT CARS and the leaderboard show the original cars, melted as a CD32 TV showed them.
- The old SETUP MODEM button (CLASSIC / REMASTERED from 0.1.1) is README again. End no longer switches anything;
  the hints on the pages and the Insert panel no longer speak of the two modes.
- Display: FULLSCREEN (a borderless window as large as the desktop, the default) or WINDOW; BORDERLESS WINDOW is
  gone (`display=borderless` in `widemarks.ini` is read as fullscreen).
- Track selection: only the thumbnails of the enlarged tracks, read in parallel when the game starts, each fading
  in (and out before another page's).
- The page of a loading track has no CANCEL button (Esc still stops the loading).
- Leaderboard: the pointer no longer jerks (the page was read again, 50-70 ms, at every stop of the mouse: the game
  drew its own pointer into the picture there).
- Only the HI-RES size of the new cars is read (less memory and less reading); nothing is read for the menus.

### Ultimate SuperSkidMarks Recomp 0.4.9
- REMASTERED MODE, race: drawn by the graphics card. The remastered track stays on the card (sent once per
  track), the skid marks are a layer of their own made again only where they change, the game's sprites and
  scoreboards go as a picture at the game's own size (2.3 MB instead of 9.3 MB a frame) and the remastered cars
  come from a store of their pictures on the card. The CPU no longer makes the 2032 x 1144 picture at every frame;
  the result is the same picture. Computers without this ability of the card use the old way.
- Smooth motion in every mode: the frames of the game now follow the clock of the computer, one every 20 ms. The
  sound used to set the pace, and the sound card takes its samples in blocks (21 ms or more), so frames ran in
  bursts of two and the cars moved forward by jerks (rotations looked fine), also in CLASSIC MODE. The sound
  follows the clock now (its rate nudged by at most 0.5%, no change of pitch) and gets a larger margin after a gap.
- On slow computers the game and its sound keep 50 frames a second: when a picture is really late, the next frame
  of the game is run at once and that picture is left out (at most 3 in a row).
- FULLSCREEN uses a 50 Hz display mode when the screen has one at the size chosen: every frame of the game shown
  for the same time (at 60 Hz one frame in five stays twice as long).
- The game runs in a thread of its own: its frames and its sound go on at 50 Hz whatever the rest is doing
  (reading files, drawing the menus, waiting for the screen). The other thread takes the controllers and draws the
  pictures; the two share the machine only while the game gives it its input and while a picture reads it.
- The remastered cars no longer stop the menus: the picture of each vehicle in the menus is read in the background
  when the game starts (only the part of the file it is in), the whole set as soon as SELECT CARS shows the vehicle
  (ready for the race); the sets not used for a while are let go above 360 MB. PNG files are read faster (the same
  pixels).
- SELECT CARS, REMASTERED MODE: a name a little too long for its button (CRIMSON) is drawn just that much smaller
  instead of at half size.
- last_run.log: every picture late by more than 60 ms, with the time of the game, the picture and the screen.
- REMASTERED MODE, menus: never drawn larger than the screen (2032 x 1144 on a 1920 x 1200 screen was drawn by
  the CPU only to be made smaller by the card).
- Technical panel (Ins): real measures every second: game frames run (50 = full speed), pictures shown, the longest
  wait between two pictures, pictures left out, gaps in the sound; "DRAWN BY THE GRAPHICS CARD" in a race.

### Ultimate SuperSkidMarks Recomp 0.4.8
- REMASTERED MODE: the 18 remastered vehicles right in every slope (jumps, climbs, banks), not only on the flat:
  glass, engine and tyres of the tilted pictures are now taken from a simple 3D model of each vehicle that knows
  where they are (the flat pictures, already checked, tell the model which part is which; the 25 slopes of the game
  were measured on the original pictures), instead of guessing them from the picture alone. Glass no longer on the
  wheels (BigFoot, Truck, F40 and the others), the Truck's and the Camaro's engine on the bonnet and not on windows
  or wheels, windscreens seen from above in glass. The pixels and shading stay those of the original pictures; the
  flat pictures are unchanged.
- REMASTERED MODE: the paint of the remastered cars in every colour: the lit edges and the soft glints kept a patch
  of light red on the cars that are not red (they were not taken as paint); now they are the car's colour, lighter.
- REMASTERED MODE, leaderboard: the car at the left of each row whole (it was cut) and the columns of text spread
  over the room left, the last one with room for "100% COMPLETE" (there was empty space at the right).
- SELECT CARS: the right button (or a controller's second button) on the car goes back one car every time (after a
  click of the other button it could go the other way: the page changes the car when the button is pressed and
  read the button of the previous click).
- REMASTERED MODE faster (0.4.8 feedback: 33 frames a second in the race and jerky menus and music on a slower
  computer): the picture goes to the graphics card in its own 32-bit format (SDL converted the whole picture again
  on one core at every frame), the threads that share the drawing are made once and kept, the picture of CLASSIC
  MODE is no longer made in a race when the remastered one is shown.
- Technical panel (Ins): the time of a frame split into the game, the picture and the screen (SCREEN includes the
  wait for the screen's refresh).
- Builds with Visual Studio again (a GCC-only function in the race picture).

### Ultimate SuperSkidMarks Recomp 0.4.7
- REMASTERED MODE: the VW, the Porsche, the Camaro, the F1, the Mini, the Truck, the Midget, the Cow and the Caravan redone from the original pictures themselves, at their resolution (the
  same pixels; the dithering of the paint turned into clean tones; glass, rims, lamps and trim in their own colours;
  the white glints on the paint softened into the paint's colour), the first of the remastered cars made one at a
  time.
- REMASTERED MODE: the Camaro's engine on the bonnet in metal (not glass); the F1's front wing in solid grey,
  brighter when the car faces the light (south-west).
- REMASTERED MODE: the Mini's white roof painted and shaded; the Truck's engine and cargo bars in metal, its bed
  with lit and shadowed inner walls; a glare on the windscreen when the car faces the light (south-west), as the
  original Truck has it (Mini, VW, Camaro, Porsche).
- REMASTERED MODE: the Midget's roll cage in metal; the Caravan's ACID logo in black on the white roof, the window
  on one side in glass, on the other side the door (light grey) and the window with its blind down, the flaps over
  the end windows in a darker shade of the paint.
- REMASTERED MODE: nine vehicles of the CD made the same way (BigFoot, Buggy, Convertible, Cosworth, Countach,
  F40, Herbie, HotHatch, Supra): glass kept off the tyres, glints as oblique lines, the
  Convertible's interior dark, Herbie's panel seams drawn a shade darker. They are known by their pictures like
  the base vehicles (in the race, SELECT CARS and the leaderboard); the .set files are found with any case.
- REMASTERED MODE: the shadows of the cars are the game's (on the ground and in a jump), drawn whole and see-through
  under the new models; the models have no shadow of their own, as the original pictures.

### Ultimate SuperSkidMarks Recomp 0.4.6
- Caravans: they are drawn again (CARAVANS in SETUP PLAYERS: they were in the race and hit the cars, but the
  picture of the port drew only the cars), in every mode.
- The horn no longer stops the steering: the car steers while the horn sounds (controllers and keys).
- B on a button with several values: always one value back (it sometimes went forward: the port dropped the "back"
  before the game had seen the button released; a very short press did not reach the game).

### Ultimate SuperSkidMarks Recomp 0.4.5
- Controllers: the horn (X / third button) now sounds on JOYSTICK 1 and 2 (it is the second button of the Amiga
  joystick for the game; before, the car steered to one side). B goes one value back on every button with several
  values (colours, cars, controls, laps, display...), A one value forward; elsewhere B is still "back".
- P (or Start) pauses the race; Esc during the pause leaves the race.
- REMASTERED menus: the paddles of the pong follow the controllers as in CLASSIC MODE; a button held down is drawn
  pressed; the words REMASTERED at the sides move the other way.
- SELECT CARS (REMASTERED): a new car model no longer disappears when the pointer or the controller is on its
  buttons; the picture of the car and its colour are two separate buttons; SAME CAR / DIFF CAR show the cars
  actually raced (the models of DIFF CAR stayed with SAME CAR); the pointer of CLASSIC MODE no longer shows inside
  the pictures of the cars without a new model.
- CLASSIC MODE: the cars melted as on a TV keep a sharp outline (closer to pixel art; the checkerboard inside and
  the shadows still melt), and the pointer over a car of SELECT CARS no longer uncovers a square of checkerboard.

### SkidMarks Recomp 0.8.9
- The first start page as the menu of WideMarks (see above).

## WideMarks 0.3.0 (2026-11-24)

### Ultimate SuperSkidMarks Recomp 0.4.4
- The fade between CLASSIC and REMASTERED MODE also with the switch of the main menu, not only with End.
- REMASTERED menus with a controller: the directions move the choice in the remastered layout (the game moved it by
  the places of its own 4:3 page, so the main menu could not be used); fire acts on the gadget chosen.
- No more frames of CLASSIC MODE between pages, from a menu to a race and from a race to the leaderboard: the last
  remastered picture stays until the next one is ready (3 s at most).
- SELECT CARS: each picture shows the vehicle of its own car (taken from the program's table of the cars; before,
  every picture showed the same one, RANDOM did not change them and the caravan could appear); the name of a
  player stays above his own car.
- SETUP PLAYERS: no numbers by the players.
- Leaderboard: each car of the race is given to one row only (two rows with the same colour after a race).
- Jumps: the shadow of a car in the air is the game's own, on the ground, see-through (the shadow of the model
  stayed under the car).
- Speed of the remastered menus: the page is no longer read again when the pointer moves to another button (the
  game's pointer, drawn into the picture, changed it every time: 15-45 ms), the box behind the buttons is no longer
  read as text, the highlight is drawn over the cached page, the pong is enlarged with fixed-point arithmetic.

### Ultimate SuperSkidMarks Recomp 0.4.3
- End (CLASSIC MODE <-> REMASTERED MODE) with a short fade at any time, as in SkidMarks Recomp: the picture dims,
  the mode changes at the darkest point, the picture comes back.
- REMASTERED menus: the pong works as in CLASSIC MODE (the mouse moves the paddles), and the pointer stays in the
  menu area at the top.
- SETUP PLAYERS (REMASTERED): two areas apart, the four buttons of the page at the left and the eight players at the
  right (numbered, two columns of four); the name of a player is a text field of its own colour; writing in it shows
  the field and its cursor; places and sizes never change with the texts (a name being written no longer moves the
  buttons); the players of a removed car disappear.
- The cycles no longer show, even for a moment, the values the port does not offer (REMOTELINK, CTRL KEYS, a
  JOYSTICK without its controller, SINGLE SCREEN, LO-RES with two players or more).
- Track selection (REMASTERED): the remastered thumbnails appear by themselves as soon as they are ready (before,
  the classic ones stayed until the pointer moved).
- Leaderboard (REMASTERED): the controller works as in the original (the game's own choice is highlighted); the
  values of every row in the columns of the original, whatever the length of a name; black cars no longer shown with
  the colour of the car next to them.
- Main menu (REMASTERED): the piece of the last track in the pong comes from the remastered track also when the track
  in memory is no longer recognised.
- Remastered cars in the race: in a jump the shadow stays on the ground, below the car as far as the game draws it.

### Ultimate SuperSkidMarks Recomp 0.4.2
- REMASTERED MODE menus, new layout: the menu area spans the whole width at the top (main menu = a table of 3 rows x
  4 columns: START MATCH RACE, START CHAMPIONSHIP, LAPS, DIRECTION / SETUP PLAYERS, SELECT CARS, race display,
  sound / CLASSIC-REMASTERED, resolution, display mode, EXIT), the "pong" under it at the size of the original page:
  the picture of the four cars enlarged smoothly, or the piece of the last track drawn from the remastered track; at
  its sides REMASTERED scrolls up and down. Pages taller than the original menu window (leaderboard) use the whole
  screen. One size of text for the whole main menu.
- Speed of the remastered menus: the page is read again (gadgets, texts read back from the screen) only when it
  changes, the menu area is cached, and the picture is made at the largest whole scale that fits the screen (it was
  made larger than a 1440p screen). Before: about 25 ms a frame, the sound stuttered and the pointer was slow.
- No more frames of CLASSIC MODE between remastered pages, at the start and before a race; no more SINGLE SCREEN
  shown for a moment when the race display is changed.
- Mouse: a click shorter than a frame is not lost; a button held through a change of page does not act on the new
  page. The buttons of the remastered leaderboard work (RACE AGAIN, CHANGE TRACK, CHANGE CARS, EXIT); its rows show
  position, progress, points and the remastered car.
- SELECT CARS shows the remastered model of the vehicle chosen (taken from the program's list of vehicles; before,
  the picture on the screen was not recognised and the original one stayed).
- Remastered cars in the race: the PLAYER tag no longer moves the car; a car turning on the spot no longer wobbles
  up and down (each model turns about one point per slope, placed at the average centre of the original pictures).
- Alt+Tab out of fullscreen: the game waits while minimised and the textures lost by the graphics driver are made
  again (before: the game ran on unseen and the screen could stay black).

### Ultimate SuperSkidMarks Recomp 0.4.1
- Remastered cars: front and back the right way round (the black panel with white dots is the number plate at the
  back); the 25 slopes of the track as the original pictures (the ground tipped across and along, 10 degrees a
  step); the size of the original cars (measured on the sprites: about 1.0-1.1 times).
- REMASTERED MODE menus, 16:9, "Carbon" theme: every page of the game (main menu, SETUP PLAYERS, SELECT CARS,
  SELECT CHAMPIONSHIP, track selection with the remastered thumbnails, leaderboards) drawn again from the game's
  own gadget lists: page title, rows of buttons with columns as wide as their longest value, the remastered cars in
  SELECT CARS (colour name inside the cell) and in the leaderboard; the texts the program writes itself read back
  with the game's font. The PC pointer moves over the new page, the game's pointer is put on the gadget under it.
- REMASTERED MODE in the menus (4:3 view, when a page is not recognised): SELECT CARS and the leaderboard show the new cars (SELECT CARS recognises the
  vehicle from the picture of its .set file, the leaderboard from the car records).
- Insert: technical overlay as in SkidMarks Recomp (fps, time of a frame, CPU use of the process, memory, video
  driver and renderer, output, audio, mode). End switches CLASSIC / REMASTERED MODE at any time (since 0.3.0).

### Ultimate SuperSkidMarks Recomp 0.4.0
- REMASTERED MODE: new cars, pixel art drawn for the port from 3D models of our own (assets/ussm/cars: the nine
  base vehicles, 32 directions, three wheel pictures turning with the distance driven), painted with the colour of
  each car; HI-RES uses half-size pictures. Vehicles from other files keep the original pictures. Not yet: the
  tilted pictures of the slopes (the flat one is used), the cars on SELECT CARS and the leaderboard.
- Cars in the race: the TV blend of the checkerboard in LO-RES and SPLIT SCREEN, in CLASSIC and (until the new
  cars) REMASTERED MODE; HI-RES keeps the sharper super-hires pictures in both modes. The PLAYER tags above the
  cars are no longer blurred. SELECT CARS and the leaderboard show the blended cars in both modes.
- Track selection in REMASTERED MODE: the mouse pointer stays in front of the thumbnails, and the classic
  thumbnails no longer flash while it moves over them.
- Controllers as in SkidMarks Recomp: first button accelerates, second button brakes in the race and goes back on
  the other pages (as Esc), third button sounds the horn.
- The "#" of the menu font: both horizontal strokes go one pixel past the vertical ones.
- CI: builds only for a version tag (with the release) or when started by hand; pushes and pull requests do not
  build.

### SkidMarks Recomp 0.8.8
- Controller state shared with Ultimate SuperSkidMarks Recomp (third button); "#" of the fallback font as above.
  The game itself does not change.


### Both games
- Remastered tracks in one pool for the two games, `games/shared/tracks/<key>.png`, named by the content of the
  track (its colours and bitplanes) and by the version of the pipeline. Ultimate Super Skidmarks carries the 12
  tracks of Skidmarks byte for byte: the game prepared first enlarges them, the other finds them in the pool. The
  pictures SkidMarks Recomp made before (`games/skidmarks/remastered/tracks`) are moved into the pool, not made
  again. Same pipeline as before (realesr-animevideov3 + realesrgan-x4plus 50/50, trackcrisp).
- Crunch-Mania LZH mode ("CrM2") in the core depacker: the 12 tracks of Super Skidmarks use it.

### Ultimate SuperSkidMarks Recomp 0.3.0 (2026-11-23)
- REMASTERED MODE: the 24 tracks enlarged 4x at the first start (the 12 not already made by SkidMarks Recomp) and
  drawn at the resolution of the screen in every mode of the race (LO-RES, SPLIT SCREEN, HI-RES): the picture of
  the port is made 1-3 times larger (by the height of the screen), the remastered track resampled once to that scale.
  Skid marks, the texts of the scoreboards and anything else the game paints on the track are laid over it in the
  game's colours, with smooth edges; the colours follow the fades of the game. The cars are still the original ones.
- Track selection in REMASTERED MODE: the six thumbnails of the page are recognised and drawn again from the
  remastered tracks (512 x 258, made at the first start).
- End switches CLASSIC / REMASTERED MODE at any time, also in a race, as in SkidMarks Recomp.
- The first start makes the remastered tracks after the game code; if the upscaler is added later, at the next
  start. F12 saves the picture at the size shown.

### SkidMarks Recomp 0.8.7
- Remastered tracks in the shared pool (above); nothing else changes.

## WideMarks 0.2.9 (2026-11-23)

### Ultimate SuperSkidMarks Recomp 0.2.4
- DISPLAY MODE of the race: the port chooses the next mode itself, so the cycle always has two modes (1 player
  LO-RES / HI-RES, 2-4 players SPLIT SCREEN / HI-RES), with either mouse button. The game's own next mode plus the
  step backwards of the right button gave SINGLE SCREEN or SINGLE HI-RES, and from there the cycle stayed there.
- 4 players: the cars were twice as wide, black, and the PLAYER tags black instead of white. With four players the
  game keeps the band of the menu on the screen (lores sprites, the race colours only in one sprite bank): the port
  now draws the cars with the sprite resolution and the colours of a race (SPLIT SCREEN and HI-RES).
- HI-RES: the whole track is shown, all its rows (the game shows one row in two). The texts of the scoreboard of
  some tracks are drawn on the rows the game skips, so the scoreboard looked empty.
- Engine sound after Esc: when the race was left early the engine could keep looping on a channel (at full volume
  on the results page). The guard now also mutes the sample a channel plays at the last frame of the race.
- Music after a race: the guard took the "null" sample the music replayer leaves between the notes for an engine
  and kept the music muted after the race (often with 3-4 players). Samples shorter than 64 words are never engines.

### Both games (SkidMarks Recomp 0.8.6)
- Fallback menu font: "#" has a gap between its two vertical strokes.

## WideMarks 0.2.8 (2026-11-22)

### Ultimate SuperSkidMarks Recomp 0.2.3
- Display modes of the race: 1 player LO-RES / HI-RES; 2-4 players SPLIT SCREEN (LO-RES) / HI-RES. HI-RES is one
  still view of the whole track for every number of players (4 pixels cut at each side): the camera no longer moves
  by those few pixels following the car, and no split screen is needed when every car is always on the screen.
  The single screen modes (the leading car drags the others) are gone, also for 2 players. Under HI-RES with 2-4
  players the game runs its split hi-res mode (shown as HI-RES), so nobody is dragged.
- With 4 players the race picture starts with the countdown (the port knows the race from the car pictures the
  race loop builds), no longer with the first move of a car.
- Countdown beeps with 3 and 4 players: the game plays them on two channels that carry engines, and the engines
  covered them; the port plays them on a sound voice of its own (`us/extravoice.h`).
- Window sizes in 16:9, like the races: 1016x572, 1524x858, 2032x1144 (only those smaller than the desktop); the
  menus keep 4:3 with black bars.
- Debug players: SETUP PLAYERS offers JOYSTICK 1 only with a controller connected (as without debug), ARROW KEYS,
  DEBUG 1 and DEBUG 2; no more JOYSTICK 2 without a second controller, no KEYPAD.

## WideMarks 0.2.7 (2026-11-22)

### Both games (Ultimate SuperSkidMarks Recomp 0.2.2, SkidMarks Recomp 0.8.5)
- Menu font: the games ask AmigaOS for topaz 8, the font of the Kickstart ROM. If the folder of your game files holds
  a Kickstart ROM image (also an encrypted Amiga Forever one with its `rom.key`), the first start takes the real
  topaz 8 from it (`topaz8.bin`; the ROM is not copied). Otherwise a font made for WideMarks with the weight of topaz
  (strokes two hires pixels wide).
- Ultimate: the port draws the race only while the chipset really shows the track: some pixels the chipset drew
  in the frame are compared with the track at the game's window. The old race copper list stays in memory after the
  results, and the port took it for a race: the pages after the results were covered by a still picture of the
  track and the game could not be used. Also no empty track while the race is prepared, and the engine guard
  knows when the race ends. (0.2.1 asked for a car sprite instead: never found, the race stayed 4:3.)
  A page that shows the track in a band under its gadgets (the pages after a race, like the picture of the main
  menu) is not a race: the track bands must be at least 80% of the display. `last_run.log` notes when the race
  picture starts and stops ("[race view]", with the bands of the display).
- Split screen for two players: each view follows the car the game's own split view follows (the slots of SETUP
  PLAYERS are not car numbers: a second player in the second column was not followed).
- Split screen: the car of each view is chosen once per race (the car the game's own split view shows most in
  its first frames) and kept; the race picture no longer drops to 4:3 for a few frames when cars cover the sampled
  lines. Before, the views jumped to another car for a moment.
- The paddles of the pong under the menus no longer wrap to the top when moved by the computer, a joystick or the
  keys (limit $93 on every path, not only the mouse).
- 3 and 4 human players: DISPLAY MODE offers SPLIT SCREEN and SPLIT HI-RES only (the single screen modes, where
  the leading car drags the others, are gone for them). The game had split modes only for 2 and 3 humans; with 3 it
  splits the screen itself and nobody is dragged (measured). With 4 the game keeps a still picture while the race
  runs: the port draws the four views from the cars. 2 players keep all the modes.
- The views of the split screen follow the right cars: the game gives the human players the first cars in the
  order of the players (a player in the second column of SETUP PLAYERS drives car 2, not car 5).
- The engines of all the human players (one Paula channel each) stop with the race.
- Debug players (`debug_players=on`): keys 1 and 2 accelerate the cars on DEBUG 1 and DEBUG 2 (JOYSTICK 3 and 4).
- The S of the fallback font had a hole in its top curve.
- New in the nucleus: `formats/kickrom.*` (Kickstart images, topaz 8 of graphics.library); `ui/topaz.h`.

## WideMarks 0.2.6 (2026-11-22)

### Launcher
- The mouse follows the window: the item under the cursor is worked out from the cursor in the window (window
  points, output pixels with the scale of Windows, then the picture), not from coordinates already converted by the
  renderer (they could be converted twice).

### Ultimate SuperSkidMarks Recomp 0.2.1
- A race is drawn by the port only while the game shows the cars (one of its sprites is the picture of a car):
  no more empty track for a second and a half while the race is prepared, and a page shown after the results whose
  bitmap the game put in the memory of the track is no longer taken for a race (the display stayed covered).
- The check of the cars looks at every sprite pointer of the display (start of the bands, the copper list inside
  them, the chip registers): looking only at the start of the bands found no car, and the race stayed 4:3 without
  the TV blend of CLASSIC MODE.
- Menus: the letters (topaz 8, asked by the game) have strokes two hires pixels wide, as on the Amiga; before they
  were one pixel wide, thin and faded.
- The engine stops with the race picture: the guard no longer depends on the program counter (in the recompiled
  game it is only updated at the jumps), so the engine is no longer heard over the results.

### SkidMarks Recomp 0.8.4
- The sound effects of the race no longer stop before the start: the end of the race (only the music heard) needs
  the game's music player first seen stopped during the race; the menu music could still be "playing" at the
  countdown.
- PRACTISE on the track page in REMASTERED MODE: the game's own letters drawn in the style of the remastered titles
  (OPTIONS, SELECT CAR), not in the font of the options labels.

## WideMarks 0.2.5 (2026-11-22)

### Ultimate SuperSkidMarks Recomp 0.2.0
- Widescreen races: the race is no longer the 304 pixel window of the Amiga screen. The port draws it itself, 16:9,
  from what the game keeps in memory: the whole track (1024 x 516, with its skid marks and texts as the game paints
  them), every car from its record and from the picture the game builds for it every frame, also outside the
  game's window. One player: the game's camera, wider and as high as the picture. HI-RES shows almost the whole
  track. Menus and other pages stay 4:3.
- Split screen for 2, 3 and 4 human players, in LO-RES and HI-RES (LO-RES, SPLIT SCREEN, HI-RES, SPLIT HI-RES):
  two players = two columns side by side (player 1 left, player 2 right), three and four = a 2 x 2 grid (1UP and
  3UP on the left, 2UP and 4UP on the right; the fourth quarter empty with three players). Every view follows its
  player's car, at the scale of one player. SINGLE SCREEN and SINGLE HI-RES keep one view for everybody, as the
  original (the leading car drags the others).
- CLASSIC MODE: the cars of the widescreen race melt as on a TV, as before.

### Launcher
- The launcher is a window of fixed size, and the page of the first start of both games stays in that window (the
  display mode of the game applies only when the game starts).
- Pictures enlarged by a scale that is not an integer (Ultimate's 640 x 572 on a 1080 or 1440 lines screen) are
  first enlarged by whole pixels, then only the rest is smoothed by the graphics card: the thin letters of the menus
  are as sharp and as bright as on the Amiga (before: a plain smooth scale, letters faded).

### Ultimate SuperSkidMarks Recomp 0.1.5
- The engine is heard from the green light: the game started the engine sample 48 frames after the countdown
  reached zero, while the car was already moving in silence.
- The engine stops with the race: when the race loop stops, a channel still looping the engine sample is silenced
  until another sound takes it (it went on over the next page).

### SkidMarks Recomp 0.8.3
- The music is always the remastered one; REMASTERED MODE switches the graphics and the sound effects of the race.
- Remastered music: when the game jumps to another piece (a new page), the notes of the old one stop (a looped
  sample, the lead guitar, could go on under the new piece).
- REMASTERED MODE: the title PRACTISE of the track selection is drawn in the remastered look of the menus.
- The end of a race: when the game starts its music, every sound effect stops (engines included, in both modes), as
  on the Amiga.

## WideMarks 0.2.4 (2026-11-22)

### Ultimate SuperSkidMarks Recomp 0.1.4
- Engines: the cars had no engine sound. The game fills the tables of pitch and volume of the engines with FOR loops
  on floating point numbers, and the comparison of mathffp.library (SPCmp) gave the opposite answer, so the loops
  never ran (tables of zeros). The flags of SPCmp are now those the loops of Blitz Basic expect. Crashes and horn
  checked as well.
- The paddles under the menus no longer wrap from the bottom to the top of the picture: the mouse moves them inside
  the limit (also during the frame in which they are drawn).
- SPLIT SCREEN with fewer than 8 cars after a race with more: the cars no longer in the race were drawn in the
  second view, in the air, as the last race had left them. They get back their starting state before a race loads.
- EXIT: no more error message at the end (a display call of intuition.library that the game makes when it quits).
- Tests of 3 and 4 human players without enough controllers: `debug_players=on` in the `[ussm]` section of
  `widemarks.ini` (or `--debug-players`) offers every control in SETUP PLAYERS, JOYSTICK 3 and JOYSTICK 4 named
  DEBUG 1 and DEBUG 2, so that a race with up to 4 humans can start.

### SkidMarks Recomp 0.8.2
- REMASTERED MODE, OPTIONS: the values are read from a wider area of the game's page (the left column of
  CHAMPIONSHIP and of some team logos, "THE" of THE GLORY BOYS were cut).
- REMASTERED MODE, PRACTISE: no car over the title of the track selection (the original has none there).
- REMASTERED MODE: the engine that the game leaves looping on Paula after a race is not heard (the engines are the
  port's in this mode; CLASSIC MODE keeps the original's sound).
- The page of the first start uses the display mode of the game (borderless by default) from the beginning.

## WideMarks 0.2.3 (2026-11-21)

### Ultimate SuperSkidMarks Recomp 0.1.3
- CLASSIC MODE: the cars as the TV of a CD32 showed them. The AGA/CD32 cars are drawn with a checkerboard of the car
  colour and a dark tint (the shadows: dark and ground), made to melt on a TV; the picture now melts it the same way
  (each pixel mixed with its neighbours, 1-2-1 across and 1-6-1 down) around the car sprites of the race and of the
  leaderboard and on the car pictures of SELECT CARS. The pointer, the ball and the paddles of the menus stay sharp;
  the game's data are untouched.
- Mouse: an Amiga mouse again, as in the original (relative mode, held by the window while the game runs). The
  pointer no longer lags behind the hand after the edge of the menu box, and the paddles under the menu go on moving
  with the mouse as in the original; they stop at the edges of the picture (moved by the mouse they went out at the
  bottom and came back at the top).
- Main menu in the order of the PC version (DISPLAY MODE, RESOLUTION and CLASSIC/REMASTERED MODE in the first column,
  LO-RES... in the second, EXIT in the third). Display: BORDERLESS WINDOW by default; in a window three sizes with
  the shape of the picture (640x572, 960x858, 1280x1144, those smaller than the desktop); fullscreen and the
  borderless window always at the desktop resolution (RESOLUTION shows DESKTOP).
- SETUP PLAYERS: the right button went two controls back (the page steps itself, then the library stepped again):
  COMPUTER could be skipped, REMOTE LINK and JOYSTICK 4 could appear, the count of human players went wrong. Both
  buttons now step once, through the controls that can be chosen.
- Esc in a race shows the leaderboard of the race (it went on to the track selection).
- SELECT CARS: RANDOM (was the empty HDINSTALL button) gives every player a car at random (not the colour) and sets
  DIFF CAR.
- The title bar names the game and its version: "Ultimate SuperSkidMarks Recomp ver. 0.1.3 (WideMarks 0.2.3)".
- amigacore: `Machine::setSpriteMask` (optional: which sprite is in front at every pixel; off by default, nothing
  changes for the other games).

### SkidMarks Recomp 0.8.1
- Display as in Ultimate SuperSkidMarks Recomp: in a window three 16:9 sizes (1280x720, 1600x900, 1920x1080, those
  smaller than the desktop); fullscreen and the borderless window always at the desktop resolution.
- REMASTERED MODE: a track whose height grid the game changes a little while it races (track 3 of set 2) was not
  recognised and stayed classic: the track is now found by the nearest grid.
- The title bar names the game and its version: "SkidMarks Recomp ver. 0.8.1 (WideMarks 0.2.3)".

### WideMarks menu
- The menu leaves the mouse free; only a running game holds it.

## WideMarks 0.2.2, Ultimate SuperSkidMarks Recomp 0.1.2 (2026-11-21)
- Mouse: the pointer of the game follows the mouse of the PC, at its speed, over the whole menu (it moved too slowly,
  only in part of it: SDL already gives the motion in pixels of the picture); the mouse stays in the window.
- Track selection: after PREVIOUS PAGE the race loaded a track of another page (the loading of a race went on in
  the direction of the last page button).
- Esc in a match race opens the track selection (Esc again: main menu). START MATCH RACE always opens the track
  selection (it raced again on the last track).
- Main menu: LINK is DISPLAY MODE (WINDOW / FULLSCREEN / BORDERLESS WINDOW), README is RESOLUTION; F1 opens the
  README page. Alt+Enter: window / borderless window.
- Controls: one keyboard player (ARROW KEYS or KEYPAD); SETUP PLAYERS offers only the controllers found, and a player
  on a joystick that is not connected gets the keyboard. Right Ctrl accelerates and Right Shift brakes in both
  keyboard controls; horn on the key left of Right Shift and on keypad 0 (in the original: left and right together;
  on a controller: B).
- HI-RES race: a column at the right edge showed a part of the bitmap the game does not draw (amigacore: AGA hires
  in FMODE 3 starts 8 lores pixels later, as lores). The other modes, and Skidmarks, are unchanged.
- `dm::Video::window()`.

## WideMarks 0.2.1, Ultimate SuperSkidMarks Recomp 0.1.1 (2026-11-21)
- Keyboard: the keys reach the game (the key matrix and the key buffer of keyboard.device, read directly by the
  Blitz program): ARROW KEYS and KEYPAD in races, names in SETUP PLAYERS, Esc. CTRL KEYS is gone; KEYPAD can always
  be chosen.
- Esc goes back on every page (CANCEL, OK or EXIT of the page); in a race, also before the start, it stops the race
  and closes the leaderboard: main menu after a match race, SELECT CHAMPIONSHIP in a championship.
- Track selection: PREVIOUS PAGE and NEXT PAGE (were READ FLOPPY and READ CD) go through the four pages of six tracks;
  the page opens on the first page (or the current one). Loading a race: "LOADING TRACK #X", X = 1-24.
- Main menu: the old SETUP MODEM button switches CLASSIC MODE / REMASTERED MODE (kept in widemarks.ini).
- Car selection: the right mouse button also takes the car back (it took only the colour back).
- Fullscreen: the picture fills the screen keeping its shape (it was kept at an integer scale, 1x on 1080 lines).
- Races at the speed of the A1200: the wait for the bottom of the picture is counted as a frame (the port took races
  for loadings and ran them faster).
- amigacore: car colours (BPLCON4: even sprites from bits 7-4, odd ones from bits 3-0, they were swapped), super-hires
  sprites (the cars of the HI-RES modes are half as wide), slow RAM at $C00000 (`setSlowRam`), `beamLine()`.
  Skidmarks gives the same pictures as before.

## WideMarks 0.2.0, Ultimate SuperSkidMarks Recomp 0.1.0 (2026-11-21)
- Ultimate Super Skidmarks is playable: *Ultimate SuperSkidMarks Recomp* 0.1.0, the game as it is ("classic"): the
  menus and pages of the original, races in LO-RES, HI-RES and the split and single screen modes, championships,
  up to four players. `widemarks --game ussm`, or ULTIMATE SUPER SKIDMARKS in the menu of WideMarks.
- Your files: the folder `SuperSkidmarks+` of the CD (Super Skidmarks+, the game the CD starts) or the data folder of
  the WHDLoad install (`SuperSkidmarks+CD`). The first start copies them into `games/ussm/gamedata`, translates the
  program (`skid2cd`, Blitz Basic 2) to C and compiles it into `ussmcode.dll/.so/.dylib`.
- Menus of the PC version: SETUP MODEM and LINK keep an empty, inactive button (room for new functions), HDINSTALL is
  gone from the car selection, the display modes that need a serial link (LINKED LEFT/RIGHT) are left out; the right
  mouse button takes a value back (car, colour, any choice), the left one forward as before.
- Controllers in the order of the system are JOYSTICK 1, 2, 3 and 4 of the game (3 and 4 as the 4 player adapter of
  the parallel port); JOYSTICK 2 shares the mouse port and takes it over when it is used. ARROW KEYS, CTRL KEYS and
  KEYPAD are the keys of the PC keyboard. Alt+Enter: window / fullscreen; F12: screenshot.
- amigacore: the AmigaOS layer of a game can list folders (ExNext), CopyMem; the 4 player adapter of the parallel
  port (`Machine::setParallelJoystick`); AGA fixes: hires lines with DDFSTRT not a multiple of 8 (40 words, not 39),
  the BPLCON1 delay limited to one fetch unit (16 lores pixels in FMODE 0, half in hires), hires lines in FMODE 2x/4x
  (units of half the colour clocks). Skidmarks gives the same pictures as before.
- Several games on one `amiga::Machine`: each game gives its start as `Machine::bootGame<Tag>` and selects it
  (`useMachine()`); `Machine::boot` is defined once in `common/os/machine_game.cpp`.
- `wmbuild <folder> --game ussm --import <folder>`; developer tools of Ultimate Super Skidmarks: `usrun`, `usstatic`,
  `usverify`, `usimage` (`-DUS_BUILD_TOOLS=ON -DUS_GAME_DATA=<your files>`), environment variables `US_*`.

## WideMarks 0.1.0, SkidMarks Recomp 0.8.0 (2026-11-19)
- WideMarks: one application for the ports of Skidmarks and (to come) Ultimate Super Skidmarks. Gripmarks is now
  SkidMarks Recomp inside it, with its whole history (tags `gripmarks-v*`).
- The menu of WideMarks: Skidmarks with its state (ready, your game files needed, prepared at the next start),
  Ultimate Super Skidmarks, Track editor and Multiplayer online (coming later), Options (the folder with your files
  of each game), Quit. Keyboard, controller or mouse.
- Each game runs in its own process: `widemarks --game skidmarks` starts it directly (frontends, shortcuts); the menu
  comes back when the game ends. Also `--list`, `--version`, `--help`.
- Everything made at the first start of Skidmarks is in `games/skidmarks` (`gamedata`, `remastered`, `build`,
  `install.ini`, the game code module, the settings the game saves); our car sheets are in `assets/skidmarks`.
- `widemarks.ini` replaces `gripmarks.ini`: a `[widemarks]` section and one for each game (`[skidmarks]`).
- From Gripmarks: unpacked in the same folder, or with its `gamedata` folder chosen at the first start, the game files,
  the remastered tracks and the settings are taken over (copied); only the game code is made again. The remastered
  tracks are now made again only when the way they are made changes, not at every new version.
- `wmbuild` replaces `gmbuild` (`wmbuild <folder> [--game skidmarks] [--import <folder>] [--from-gripmarks <folder>]`,
  `--selftest`); developer tools `skrun`, `skstatic`, `skverify`, `skimage`, `wmrecompile`; environment variables
  `SK_*` and `WM_CC` (the `GM_*` names still work); CMake options `WM_APP`, `WM_LINUX_PORTABLE`, `SK_BUILD_TOOLS`,
  `SK_GAME_DATA`.
- Moved to `common/` (nothing of Skidmarks inside, for every game): the amigacore nucleus, the recompiler, the
  toolchain of the first start (compiler search, processes, modules, upscaler, self test) and the loading of the game
  code module, FFP maths, pixel art and vector art (`pixart`, `vecart`), the fonts `font8` and `menufont`,
  `trackcrisp`, the audio filters (`audiofx`), the controllers (`pads`), settings in sections, paths.
- The game itself is unchanged: the headless runner gives the same pictures as Gripmarks 0.7.1.

# SkidMarks Recomp (formerly Gripmarks)

## 0.7.1 (2026-11-18)
- One player: cars leaving the screen at the top or bottom on the left or right of the picture (beyond the game's
  own 304 pixel window) are no longer cut, shown without their body or a few lines away from their shadow. The game
  parks those cars just outside its window and their sprite lines are not where the car is: they are now drawn from
  the game's car records, as in the split screen views. Both modes.

## 0.7.0 (2026-11-18)
- REMASTERED MODE switches the music too: OFF (CLASSIC) = the game's music exactly as Paula plays it, with the full
  stereo separation of an Amiga; ON = the remastered music. Switching with End goes on with the notes playing.
- Remastered music: much less reverb (a very short room instead of a 1.5 s hall), a little presence, cleaner
  instruments (8-point Lanczos interpolation, the quiet tails of the 8-bit samples gently expanded down against the
  hiss, an equaliser per instrument: fuller bass, punchier kick, snare with body and snap, clearer guitars, no added
  layers) and a balanced stereo mix per instrument (bass, kick and snare in the centre, rhythm and lead guitars on
  opposite sides, hi-hat a little to the right). As loud as the original.
- CLASSIC: the sounds of the players' cars only, each player on his side (players 1 and 3 on the left, 2 and 4 on the
  right; one player in the centre), crashes included; no sound of the computer's cars (the game played their
  crashes anywhere on the track, also off the screen).
- REMASTERED: the players' crashes on their side; the crashes of the computer's cars are heard only when they happen
  inside a player's view, on the side of that view (one player: where they are on the screen). Engines and
  screeches of the computer's cars as before (by distance, on the side of the nearest player).
- Everything of 0.6.7 below, released with this version.

## 0.6.7 (released with 0.7.0)
- Remastered Porsche and Camaro: their sheets now have the same margin as the buggy and the pick-up, so the wing of
  the Porsche (and anything else sticking out of the original 32 x 32 sprite cell) is no longer cut in the race.
- Remastered track selection / standings page: the cars at the top are drawn with the margin of their sheets (the
  wing of the buggy was cut).
- Players without a controller of their own (a race started anyway): their cars land at once and stand still;
  player 1's fire no longer lands them.
- GRAPHICS (CLASSIC / REMASTERED) is now REMASTERED MODE (OFF / ON): it switches the sounds too. `gripmarks.ini`:
  `remastered_mode = on | off` (the old `graphics` setting is still read).
- Stereo sound by player, in both modes: each player's engine and screech on his side of the screen (players 1 and
  3 on the left, 2 and 4 on the right; with one player in the centre, where the game had it on the left), beeps and
  crashes in the centre. One screech per player instead of the game's shared one (same sample and envelope).
- Players 3 and 4: screeches (the game has none for them) and engines with the right pitch and volume (the speed
  was misread: they stayed at idle).
- REMASTERED MODE: the game's own sounds, played with interpolation instead of Paula's steps and with a little more
  presence and depth (equaliser, a touch of harmonics on top, a small room reverb); the computer's cars are heard
  (engines, screeches, crashes) as they come near a player and fade as they go away, on the side of the nearest
  player. The game code is translated again at the first start (new patch at $138CC: which car crashed).
- Screeches with the pitch of the track's surface, as the game plays them (tarmac, dirt, ice).
- Music: the game's OctaMED module followed line by line from the game's own MED player and played by the port
  with interpolation, a narrower stereo, a touch of harmonics and a room reverb (always, whatever REMASTERED MODE).
- Crashes: only those of the players and those of the computer's cars near a player are heard (the game played
  every crash of every car); no more screech of the computer's cars standing on the grid before the start.
- First start without the upscaler in tools/realesrgan: the remastered tracks are made at the next start once it is
  there; the menu note says which of the two (no upscaler / the upscaler failed).
- Remastered shadows lighter (50% instead of 85% at the centre) and they keep the colour of what is below, a little
  more saturated: kerbs, lines and earth show through.

## 0.6.6 (2026-11-17)
- Remastered shadows: a dark area (85%) with softened edges and rounded corners, drawn from the quadrilateral the game
  computes for each car (it turns and tilts with the car and follows the ground in jumps); no more holes near the
  wheels or broken shapes. The game code is translated again at the first start (new patch at $75BE).
- Remastered buggy and pick-up: no longer cut at the back in the frames where the nose is towards the camera (the
  margin of their sheets was cut to the lines of the original sprite).
- Players without a controller of their own (a race started anyway): their cars also wait over the grid and land
  with player 1's fire, then stand still.
- SELECT CAR: the frame of the large picture keeps its white top edge with the Porsche and the Camaro (the game's
  pictures of those two draw a black line over it), in both graphics modes. REMASTERED: before a car is chosen the
  large frame is empty (it showed the game's last picture, cut out of its background).
- Faster remastered race picture: the track is copied run by run and the skid marks are laid only where they are
  (track 4.3 -> 1.6 ms, marks 0.9 -> 0.3 ms at 1080 lines on a 2-core test machine; same picture). The remastered
  graphics now cost about as much as the classic ones.
- Sound: the queue of samples grows from 60 up to 120 ms when it is found nearly empty during a race (slow
  computers): no more crackles.
- Three and four players, start of the race: the cars of players 3 and 4 hover over the grid like those of players 1
  and 2 and land when their player presses fire (they landed at once, as computer cars); the race starts when all
  have landed.
- Shadows of the cars drawn from their records (all four cars with 3 and 4 players, and any car outside the game's
  own window with 1 and 2 players): from the sprite pictures the game builds for every car; in CLASSIC as the game
  draws them, in REMASTERED as the soft shadow of the other cars.
- Menus answer only the controller of player 1: the main menu, its pop-ups and the pages of the game (car
  selection, options, tracks and standings).
- Keyboard as a controller: arrow keys (no longer the numeric keypad), Right Ctrl = fire (accelerate), Right Shift =
  brake (back in the menus). These keys never reach the game: the arrow keys drove player 1's car through the game's
  own "port + cursor keys" control even when player 1 had chosen a controller.
- Remastered menus: SELECT CAR and the track selection / standings page show the kind of car each player has chosen
  (they always showed Porsche, Camaro, pick-up and buggy in that order; the race was right).
- Remastered buggy and pick-up no longer cut at the back (wing, roll bar, bed) in the frames where the nose is towards
  the camera: their sheets have frames with a margin around the 32 x 32 cell of the original sprites (176 pixels
  instead of 128; the renderer reads the frame size from the sheet, the two kinds can be mixed). The large pictures
  of SELECT CAR show the whole car for all four cars.
- Remastered pick-up: the windscreen is glass again (it had the colour of the body).
- GRAPHICS = CLASSIC applies to every menu page again: the main menu of the port in the look of the title screen,
  GAME OPTIONS and SELECT CAR exactly as the game draws them (no more redrawn pages with the game's car pictures cut
  out of their background). REMASTERED keeps the new 16:9 menus. End switches the menus too.
- Remastered Camaro: the 6 on the roof is no longer mirrored; the 6 on the doors is bolder and fills the door from
  the sill to the side window (it was on the lower half only). Car sheet, wheel frames and menu picture made again.
- Three and four players. The race is a 2UP race of the game in which the port drives cars 3 and 4 from the
  controllers of players 3 and 4 (steering, fire or stick up to accelerate, stick down or the second button to brake
  and reverse), through the game's own control routines: physics, limits and replay are the game's.
- HUMAN PLAYERS and controllers: keyboard only = 1 player; one controller = up to 2; two = up to 3; three or more =
  up to 4 (one player may use the keyboard). When more players are chosen than the controllers allow, a warning under
  the menu says how many controllers to connect, and START RACE asks first: NOT ENOUGH CONTROLLERS: SOME CARS CANNOT
  BE DRIVEN - START ANYWAY? YES / NO. With YES the race starts all the same (the cars without a controller stand still).
- Views of the race, fixed (the `split_view` and `split_shape` settings are gone): 1 player the whole 16:9 picture,
  2 players two halves of 8:9 side by side, 3 and 4 players four quarters of 16:9 (with 3 players one stays empty).
  No black areas. The views of players 3 and 4 are made by the renderer around their cars.
- The engine of every player's car is always heard: players 3 and 4 get engine voices of their own, with the game's
  engine sample, pitch and volume from the speed of their cars as the game does for players 1 and 2.
- The game code is translated again at the first start (new patches); the remastered tracks are kept.

## 0.6.0 (2026-11-16)
- Menus in 16:9, in both graphics modes (the old 4:3 menu of the port is gone; it is only a fall-back when the
  game's pictures cannot be read): the main menu, GAME OPTIONS and SELECT CAR share one look. The blueprint grid is
  drawn again across the whole width; side bands carry REMASTERED running vertically (left upwards, right downwards)
  in the letters of the logo.
- Letters and logos are pixel art enlarged by whole pixels (no vector tracing): the SKIDMARKS and ACID logos, the page
  titles, the option labels and values are the pixels of the player's own game files, read at run time; the menu
  font is the game's options font completed with signs drawn for Gripmarks. Outline, extrusion, shadow, bevel and the
  banded gradients are ours, in pixels too. Three looks, `menu_style` in gripmarks.ini: `modern` (default, Scale2x
  on the large letters), `classic` (the game's pixels, 4x) and `arcade` (white sticker rim, chrome faces).
  Nothing of the original is in the repository. `menu_bands`: dark (default), grid or black.
- GRAPHICS is now CLASSIC / REMASTERED (gripmarks.ini: `graphics = classic`; the old value `original` is read as
  classic) and applies to the menus too: with CLASSIC, SELECT CAR shows the game's own car pictures (as blocks of
  whole pixels), with REMASTERED our sheets and models. `menu_style` defaults to `classic`.
- Main menu: no more arrows, the settings in a narrower centred block with the values aligned on its right edge,
  START RACE and QUIT GAME larger, centred and set a little apart; DISPLAY becomes DISPLAY MODE; digits of the menu
  font all as wide (1UP lines up with 2UP-4UP); a controller name too long for its room scrolls.
- Remastered cars: Camaro with the number on the roof as on NASCAR stock cars (read from the right side) instead of
  the hood, and a taller number on the doors; buggy with number 1 on the nose and on both sides at the driver;
  pick-up with a longer cab, a black roll bar in the bed behind it and a dark grey bed whatever the paint.
- GAME OPTIONS: values drawn again from the pixels the game shows, the row in focus with a bar, new OK button.
- SELECT CAR: frames, lines, the four cars (our car sheets) and the large picture of the car in focus, made from our
  car models (`assets/remastered/cars/<car>_menu.png`, our drawings) with the car's name; new OK button.
- Track selection page (remastered): the paint of the four cars is checked against the colours of each car, so a car
  is no longer drawn in black or grey when the expected pixel is not paint.
- Two players side by side: the race views are two columns (`split_view = side`, default; `stacked` = one above
  the other as on the Amiga), cut to 8:7 (`split_shape`; also `full` = 8:9 and `4:3`), never stretched: same scale
  as one player, more track in height. Each view keeps its player's car well inside.
- Cars the game shows no sprite for in a view (outside its own window) are drawn from their records, in both
  graphics modes (no shadow for those).
- Remastered tracks: the signs, the people and the other small objects with strong edges keep the shapes of the
  original pixel art (Scale4x, lightly softened) instead of the softened letters of the neural upscalers. The
  tracks are made again at the first start of this version.

## 0.5.7 (not released on its own: part of 0.6.0)
- Remastered menus, first part: on the track selection and standings page the miniatures of the tracks come from the
  4x tracks made at the first start, and the four cars at the top are drawn from our car sheets (colours of the
  players, soft shadow). The other pages stay as they are for now.
- Fixed: in a championship a remastered track could be shown with the picture of the previous one (the resampled
  picture was kept by address, and the next track may be read at the same address).
- Fixed: on the standings page the points written over the cars stay visible with the remastered cars.
- Second button of the controller (Right Shift on the keyboard) on the pages of the game (car selection, options,
  tracks): back, as Esc. In a race it is still the brake.
- End switches between remastered and original graphics in the menus too, with the same fade; in the main menu the
  GRAPHICS item follows.
- Linux packages: TinyCC comes from the Ubuntu package (with its source package); 0.9.27 built from the release
  archive crashed on current systems.

## 0.5.6
- Fixed: cars vanished a few lines before the top and bottom edges of the race view, and near the top a remastered
  car took the colours of player 1. The game clips its sprites to its own window; the race picture now shows the
  whole sprite of every car (car and shadow), clipped only to the view.
- Fixed: a race with the remastered graphics no longer starts with the original cars for a few frames. The car
  sheets are read when the game starts, and the first picture of a race waits (up to a few seconds) for the
  remastered track.
- Brake button: second button of the controller (B) or Right Shift on the keyboard. It does what the original does
  with the stick pulled back and fire released: brake, then reverse.

## 0.5.5 (unreleased)
- Smooth motion on any display: a picture every 1, 2, 3 or 4 refreshes, the fewest that leave time to draw it, as
  long as that is more than 50 a second (75 Hz -> 75, 144 Hz -> 72, 240 Hz -> 80 pictures a second); otherwise one
  picture per frame of the game (50 a second, in step with the sound).
- Smoother camera: the positions of every pass of the game are recorded after each frame (before, a picture after
  2 or 3 frames run at once - the sound sets the pace - broke the smoothing and the view jumped), and the view is
  evened out over the last 8 passes (the game's camera catches up with the car in steps of up to 4-5 pixels).
- On desktops less than 1080 lines high the picture is drawn at the desktop's height (1366 x 768: about half the work).
- `--benchmark`: 20 seconds of race with the original graphics and 20 with the remastered ones (start a race),
  results in `benchmark.txt` next to the executable (pictures per second, render time, late pictures, display).
- `smooth_motion = off` in `gripmarks.ini`: always one picture per frame of the game (50 fps, in step with the sound).

## 0.5.4 (unreleased)
- Fixed the frame rate of 0.5.3 (33-39 fps): drawing a picture took longer than a refresh at 75 Hz, so every picture
  waited for the next one. Now:
  - the 1920 x 1080 picture is scaled to the window or screen by the graphics card (it was done by the CPU);
  - the race picture is about twice as fast (sprites read once, the remastered track resampled once to the output
    scale, skid marks blended only where there are any, the track drawn on up to 4 threads);
  - the smooth motion between frames is used only when a picture fits in a refresh; otherwise one picture per frame
    of the game, as before. The Insert overlay says which.

## 0.5.3 (unreleased)
- Fixed: 0.5.2 ran the race at half speed (cars, countdown, everything). The race loop runs again one pass per
  frame, as on an A1200.
- The judder is removed in the picture instead: the positions of the view and of the cars are averaged over the
  last 4 passes (the physics of the game overshoots and pulls back on a cycle of 4 passes), and with vsync
  interpolated between passes at every refresh of the display.

## 0.5.2
- Smoother races. The race loop of Skidmarks runs again at the pace of the original, one pass every 2 frames: with
  one pass per frame (the port's choice since 0.2.0) its physics overshot the positions of the cars and of the view
  and pulled them back every 4 passes, a judder of about 3 pixels 12 times a second. Loading stays fast.
- With vsync the race is drawn at every refresh of the display (60, 75, 144 Hz...), the view and the cars at
  positions interpolated between the last two passes of the game: motion is smooth whatever the refresh rate.

## 0.5.1 (unreleased)
- Remastered graphics: skid marks (and anything else the game paints on a track) are no longer square blocks over
  the 4x track. The changed pixels make a mask that is enlarged smoothly (round, clean edges) and laid over the 4x
  picture in the colour the game painted, slightly transparent.
- Remastered cars: soft, semi-transparent shadows (the shadow the game draws, which follows the ground and jumps,
  without its chequer pattern) and turning wheels (three positions of the spokes, `assets/remastered/cars/*_wheels.png`,
  advanced by the distance the car travels).
- Fixed: at the first start the menu said the remastered tracks were missing, and the race used the original ones,
  until the next start.

## 0.5.0 (unreleased)
- Remastered graphics in the race: the tracks enlarged 4x at the first start, and new drawings of the four cars
  (4x, 8 tones of paint in the colours of each player). Pixels the game changes during a race (skid marks,
  animations) and the shadows of the cars still come from the game. Read in the background when a race starts.
- GRAPHICS = REMASTERED / ORIGINAL in the main menu (saved as `graphics` in `gripmarks.ini`); End switches during a
  race with a short fade. Missing remastered files: the original graphics are used, the menu says why.
- Insert: technical overlay (frames per second, render time, video driver and renderer, output size, refresh rate,
  vsync, audio, graphics in use). Off at start.
- Local builds copy `assets` and, when `Framework/tools/realesrgan` exists, the upscaler next to the executable,
  as in the release package.
- The messages of the upscaler go to `build/upscaler.log` (kept only on errors); `build.log` has one line per model
  with its time.

## 0.4.0 (unreleased)
Distribution without any part of the original game: the program is now a launcher that makes the game on the
player's computer from the player's own copy.
- First start: Gripmarks asks for the Skidmarks AGA 1.06 files (WHDLoad `data` folder or the five ADF images) and
  copies them into `gamedata`; from then on the originals are no longer needed, also after updates.
- The 68000 program is translated to C on the player's computer (`src/recomp`, a C++ port of
  `tools/recomp/m68krecomp.py` with identical output) and compiled into a module (`skidcode.dll` / `.so` /
  `.dylib`) with the TinyCC shipped in `tools/tcc` (Windows, Linux) or the system compiler (macOS: Apple's Command
  Line Tools). A progress page shows the steps; `build/build.log` records them. `install.ini` keeps the versions and
  SHA-256 fingerprints: the module is made again when Gripmarks, the recompiler or the game files change.
- Remastered tracks are made at the first start with the Real-ESRGAN shipped in `tools/realesrgan` (needs Vulkan;
  without it the original pictures are used). The renderer does not use them yet.
- `gmbuild`: the first start without a window (`--import <folder>`, `--force`, `--selftest`).
- Recompiler: every instruction can be an entry point (`--all-entries`): no list of seed addresses is needed. The
  generated code is plain C99 with a small C ABI (`rc_get_program`, `RC_ABI`), `recomp_rt.h` is a C/C++ header.
- The game builds without the original files and without Python; the developer tools (`GM_BUILD_TOOLS`) still use
  them.
- Release workflow: Windows, Linux and macOS zips with the third-party tools and their licences (`THIRD_PARTY.md`),
  one GitHub release per tag; a self test checks the shipped compiler on each platform.
- New assets: remastered car sheets (`assets/remastered/cars`, new drawings; not used by the renderer yet).

## 0.3.1 (unreleased)
- P (or Start on a controller) pauses a race and resumes it.
- Quitting asks for confirmation in a pop-up (QUIT GAME? YES / NO); Escape in the main menu opens it.
- Fixed: heavy stuttering of music and effects in fullscreen. Exclusive fullscreen could pick the slowest refresh
  rate of the chosen resolution (24-30 Hz); it now keeps the rate of the desktop. The pace of the game no longer
  depends on the screen: if a picture takes longer than a frame of the game, the game catches up before the next.
- Fixed: RESOLUTION listed many sizes that changed nothing. A window now offers 16:9 sizes smaller than the
  desktop (and really takes that size); fullscreen offers the display modes with the shape of the desktop. Each
  mode remembers its own choice (`window_size`, `resolution` in gripmarks.ini).

## 0.3.0 (unreleased)
- Native 16:9 picture (1920 x 1080 inside, scaled to the window or screen). The race is no longer the picture of the
  emulated display: a renderer of its own reads what the game set up (track, scroll position to a quarter of a
  pixel, cars) and draws it, with the track across the whole width: about 498 Amiga pixels are in view instead of
  304. Cars outside the old window are drawn where the game's own records place them.
- Two players: both views are wide as well (still one above the other).
- Menus and the other pages: the original picture, centred in the 16:9 frame.
- Core: Crunch-Mania depacker (`formats/crm`).

## 0.2.1 (unreleased)
- Fixed: Escape (leave the race) and F10 (race again) did nothing: these keys were not sent to the game.
- Fixed: the button that chose SELECT CAR, GAME OPTIONS or START RACE was also taken as a choice by the page that
  followed (the page closed at once unless the button was released very quickly).
- Fixed: the title page of the original showing for a frame when a page was opened from the main menu or closed.
- Main menu: TRACK DISK is now TRACK SET (setting `track_set` in gripmarks.ini).
- F11 removed: the display mode is chosen in the main menu.

## 0.2.0 (unreleased)
- Main menu of the PC version in place of the title page: human players (1-4), a controller for each player
  (controllers found by the system, or the keyboard), track disk, resolution, display (window, fullscreen,
  borderless window), music and effects volumes, quit with confirmation. Three and four players can be chosen but
  not started yet (they need the new renderer with four views).
- The options panel on Escape is gone: Escape and every other key go to the game.
- Game speed: the CPU of the game is no longer a 7 MHz 68000. The race loop runs once per frame (50 per second
  instead of about 25) and the loading of cars and tracks takes a moment instead of a minute.
- No messages about memory, kinds of cars or disks: a plain "LOADING".
- Fixed: cars disappearing when they touched the top of the view (sprite DMA slots now come after the copper
  writes at the start of the line).
- Fixed: two-player split screen showing garbage cars in the lower view (the sprite comparators now work also
  while the sprite DMA is off).
- Separate volumes for music and sound effects; sound at 48 kHz.

## 0.1.0 (unreleased)
- First playable build: Skidmarks AGA 1.06 statically recompiled (68000 -> C++), no CPU interpreter in the game.
- AmigaOS calls of the game answered by C++ (memory, files, mathffp/mathtrans, interrupts, fonts).
- The launcher window of the original (serial link, modem) is skipped: AGA cars and sound on.
- Car and track disks read from the WHDLoad data folder or from the ADF images; track disk chosen in the options menu.
- Options menu (Escape): screen, picture, CRT filter, volume, track disk, control ports.
- Developer tools: gmrun (reference interpreter), gmstatic (recompiled code, no window), gmverify (every recompiled
  block compared with the interpreter).
