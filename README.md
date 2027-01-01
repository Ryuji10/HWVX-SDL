# HWVX-SDL
Turning the GC Decompilation of HWVX into a portable codebase for modding and porting!

The game code comes from the [HWVX-GC-Decomp](HWVX-GC-Decomp) submodule. The
GameCube SDK it was written against (OS, GX, DVD, PAD, CARD, AX...) is replaced
by a platform layer on **SDL3** (window, input, files, threads) and
**OpenGL 3.3** or **SDL_GPU** (Vulkan, Metal, Direct3D 12) for graphics; sound
goes through SDL3's audio streams. Everything is C, built with GCC.

## Building

Requirements: GCC, CMake ≥ 3.20, Ninja (or Make), SDL3 development files.

```sh
cmake -S . -B build -G Ninja
ninja -C build
```

Packages for Windows, macOS, Linux (AppImage, Flatpak, program `.tar.gz`; x86_64
and aarch64) and Android are built by the scripts in `packaging/`, and by CI
on every push (artifacts) and version tag (GitHub Release): see
[packaging/README.md](packaging/README.md).

This software uses libraries from the [FFmpeg](https://ffmpeg.org) project
under the [LGPLv2.1](https://www.gnu.org/licenses/old-licenses/lgpl-2.1.html).
The packages (the game's and the editor's) carry FFmpeg's
libraries, which the game loads at run time to play the PC (Bink) and PS2
(MPEG-2) movies; they are not linked into it. Each GitHub Release has the
FFmpeg source they were built from beside the packages, and
`packaging/ffmpeg/build.sh` is how (packaging/README.md, "FFmpeg").

## Game data

Not included. Use your own copy of the game: the GameCube disc (an `.iso`;
Dolphin can convert a `.gcz`/`.rvz` to one: right-click the game → Convert
File…, or its extracted files: Dolphin → Properties → Filesystem → Extract
Entire Disc, which makes a `files/` folder), the PC release (its install
folder, or its CD as an `.iso` or `.cue`/`.bin`), or the PlayStation 2 disc's
files (the folder with `XPS/ENGLISH/`, or its `.iso`).

**The launcher** (`src/port/launcher.c`) has a page for each job, picked
from the tabs along the top; Play, Quit and the status line stay at the
bottom:

| page | what it holds |
|---|---|
| Play | the releases you have imported, each with "Play this" (the chosen one says "Playing this"), and the "Start the game without this window" tick |
| Games | importing and removing each release (a folder, or a disc image) and the PS2 prototype (beta), kept for its beta content later; a disc import's progress |
| Saves | **Import saves...** and its preview (below) |
| Convert | converting to `.xdl`: coming later |
| Mods | coming later |
| Settings | what `graphics.cfg` holds beyond the game's own Graphics menu, in sub-tabs (left/right on a row switches them; the last one shown is remembered): Display (windowed or fullscreen, renderer `renderer=`, resolution scale `resscale=`, PC textures `pctextures=`, draw distance `drawdist=`, split-screen detail `splitlod=`), Audio (stereo: `stereo=gc` the GameCube/PS2 pan, or `stereo=pc` the PC's wider one; movies `movies=`), Controls (mouse steering `mousesteer=`, button prompts `prompts=`), Game (main menu `mainmenu=`, substep budget `substeps=on|off`, default off, fall guard `fallfix=on|off`, default off; both are on by themselves in a round with more than 8 cars, which is more than the release can put in one arena);
| Credits | the project (MIT licence, the repository, your own copy of the game needed), what the game is built with and each one's licence (SDL3, Mbed TLS, miniaudio, stb_vorbis, stb_image, the Input Prompts glyphs), FFmpeg's LGPL line with whether the movies found it and which release, and where the licence texts are; up/down, the d-pad or stick and the mouse wheel scroll it |

The launcher opens every time the game starts, unless you tick
"Start the game without this window"; then the game boots straight into the
chosen release, and the launcher only opens when that data has gone, or when
asked: `--launcher`, or run `hwvx-launcher` (a copy of the program the build
makes; app bundles use `--launcher`). It opens on the page you saw last
(`tab=` in `sources.cfg`), or on Play; on Games while no release is imported.
Mouse, keyboard and gamepad all work: the d-pad or stick (or the arrow keys,
and Tab) moves between the page's buttons and Play/Quit, A (Enter) presses,
B (Escape) quits, Start plays, and LB/RB (Page Up/Page Down) change the page;
on Credits, up and down (and the wheel) scroll the page.
Folders, disc images and saves are picked in the system's file dialog, which
needs a mouse or keyboard. Importing the PC CD copies its packs (out of
`HWVX.cab`) and its movies, which the PC game only ever read from the disc,
into a `pc` folder in the save folder; an installed copy may have no movies.
The PC movies (Bink, `.bik`) and the PS2's (MPEG-2, `.pss`) play through
FFmpeg 6 to 9 when it is installed (libavformat, libavcodec, libavutil, loaded
at run time, never linked; `HWVX_FFMPEG_DIR` names the folder to look in);
without it they are skipped.
Importing a PS2 disc image copies its `XPS/ENGLISH` into `ps2` (or `ps2beta`
for the prototype's).
Your choices are kept in `sources.cfg` in the save folder. On start the game
uses, in order:

1. `--data PATH` (the image, or the folder), without the launcher;
2. the release chosen in the launcher;
3. on the first run, an `.iso` or a `files/` folder next to the program (on
   macOS also next to the `.app`), in `orig/` in the current folder, or in the
   save folder (and the place used before the launcher, `datadir.txt`); on
   Android in `Android/data/io.github.alaxend0l.hwvx/files/` (or a `files/`
   folder in it) and `/sdcard/HWVX/` (the second needs "All files access",
   which the app asks for);
4. on desktop, the launcher, to import one.

```sh
./build/hwvx --data "/path/to/Hot Wheels - Velocity X.iso"
./build/hwvx --data /path/to/files
```

The other releases' data works too, as a folder (not a disc image): the PC
release's install folder (the `.xpc` packs next to `HW_share.xpc`), or the PS2
disc's files (the folder holding `XPS/ENGLISH/`, or `XPS/ENGLISH/` itself; the
`.xps` packs). Each pack is converted to the one layout the port draws as it
loads (`src/game/Port_Data.c`; PS2: `Port_PS2.c` and `Port_Geometry.c`):
the PS2's geometry is drawn without back-face culling (some of its strips are
wound the other way) and its shadow volumes are off. Its movies (`.pss`) play
through FFmpeg like the PC's, with their audio track (Sony's `SShd`/`SSbd`
PCM, which FFmpeg doesn't see) read by `src/port/pss.c`; they are shown as
decoded (720x480 to 4:3, not deinterlaced: the few frames flagged interlaced
show no combing).

Options: `--data PATH`, `--scale N` (window = 640×480×N), `--window WxH`
(any size and shape), `--fullscreen` or `--windowed` (either overrides
`graphics.cfg`), `--renderer NAME` (this run only; `auto` too),
`--res-scale N` and `--prompts NAME` (this run only; below).

`--gc-air-camera` (or `HWVX_GC_AIR_CAMERA=1`): the GameCube/PS2 trigger orbit camera. An
event's orbit around an object ends, and the camera goes back to the car, as soon as the
player's car is tipped past 60° with its wheels down or stuck (after a jump or a roll).
Default: the PC's orbit, which runs until the event's script moves the camera on.

`--pc-pan` (or `HWVX_PC_PAN=1`; `HWVX_PC_PAN=0` forces the default): the PC release's stereo pan, also
the launcher's Settings row Stereo (`stereo=pc` in `graphics.cfg`), which these override. The PC pans each sound with
DirectSound, dropping the far speaker by up to 65 dB for a sound at the side (music channels
hard left/right); the GameCube and PS2 use an equal-power table that keeps the speakers within
about 10 dB. Default: the GameCube/PS2 pan. Centred sounds play the same either way.

Resolution: the game renders at the window's size and shape, and the window
can be resized. On a screen wider than 4:3 the 3D view widens to fill it while
the HUD and menus keep their 4:3 layout in the middle (taller screens work the
same way vertically). Split screen fills the window too: each view is widened
as one view is, and each player's HUD is laid out in its own view (centred in
it, its sides at the view's edges; the original game's 10-unit offset toward
the screen's middle lines is gone, at 4:3 too). The resolution scale (Settings >
Display, `resscale=`; `HWVX_RESSCALE` below) renders at 0.5x-2x the window. Options → Graphics (a menu the
port adds) picks a resolution from the display's modes and windowed or
fullscreen; it is applied when you leave that menu and kept in `graphics.cfg`
in the save folder. It also has Gamma and FOV bars, which take effect at once. Command-line options override it.
Display also offers Borderless (`fullscreen=2`): a window over the whole desktop at
the desktop's size, whatever Resolution says. The last row, Advanced, opens a second
screen whose rows take effect at once: Anisotropic (`aniso=0|4|8|16`), Sharpness
(`texsharp=off|on`; Sharp applies the mip bias of -1 the game itself asks for, which
the port otherwise leaves out), Textures (`texturepack=NAME`: a texture pack, below),
Reflection (`reflections=off|low|high`, below), Car Lights (`lights=off|on`, below) and
Show FPS (`fpshud=off|on`). All but Car Lights are off by default. `HWVX_ANISO=16`,
`HWVX_TEXSHARP=1`, `HWVX_REFLECTIONS=high` and `HWVX_LIGHTS=0` override theirs for one run.

Car Lights (`src/game/Port_Lights.c`): where it is dark, in a tunnel, in the Underworld, at
night or in a storm, every car turns its lamps on by itself. The headlights are a picture
thrown on the world: what stands in the beam is drawn once more, its texture times the beam,
and added to what is there, so it falls on roads, walls, props and other cars. The tail lamps
do the same in red behind the car, brighter as it brakes. Where the game's cars have their
lamps painted is in `Port_LightsCars.inc`; another car's are found from its model. The world's
own lamps (its light volumes) get a glow. Only the picture changes: nothing here is read by the
game's rules, and online play is as before.

Time of day, weather and lights of a level (`src/game/Port_Daylight.c`, `Port_Weather.c`): the
worlds have their light painted on them, corner by corner. For another hour each quadrant is
read once as the level loads, how much of the sky and the sun each corner sees is worked out
with rays, on every core (half a second on two), and the corners are painted again: sun, sky,
bounce, and the lamps that shine at that hour. The sky is one of the pictures of `assets/skies`
(made by `tools/skies/make_skies.py`; nothing of the game's), or the level's own. Fog, the cars'
light and their shine follow. A world without a sky has no hours: it has moods, lit from the
ceiling, the floor or the walls. Weather falls in a box around each camera, stays off anything
under a roof, lies on what is level (snow, sand), dims and tints the hour, and has a sound of
its own; it doesn't change how cars hold the road. In level.jsonc, or a mod's `tracks` entry:

- `"daylight"`: `"dawn"`, `"day"`, `"sunset"`, `"dusk"`, `"night"`; under the ground `"powered"`,
  `"blackout"`, `"alert"`, `"toxic"`, `"meltdown"`, `"neon"`; or `{"time", "brightness" (0.3 to 2),
  "haze" (0 to 4), "turn" (degrees), "sky": "a picture in the level's folder"}`
- `"weather"`: `"rain"`, `"snow"`, `"blizzard"`, `"sandstorm"`, `"smog"`, or `{"kind", "strength"
  (0.2 to 2), "from" (degrees)}`
- `"lights"`: `{"name": {"pos", "color": "#rrggbb", "reach", "strength", "glow"}}` (a mod's track: a
  list of the same)

`HWVX_DAYLIGHT=night` and `HWVX_WEATHER=rain` put one on every level that names none.

Scenery of a level's own (`src/game/Port_Pieces.c`): models placed in a world, up to 200. In level.jsonc:

```jsonc
"pieces": {
  "ramp1": {"model": "models/Ramp.glb", "pos": [582, 294, 3039], "rotY": 2.3, "tiltX": 0, "tiltZ": 0, "scale": 1, "is": "solid"},
  "box1": {"model": "models/Mystery Gadget.glb", "pos": [600, 294, 3020], "is": "pickup", "gives": "gadget", "gadget": "any weapon", "after": 10}
}
```

- `"model"`: a `.glb` in the level's folder, in metres (a car is 2 m wide; a metre is 4.25 of the
  game's units), standing on the ground, its front at -Y in Blender.
- `"is"`: `"solid"` (its own shape, down to the triangle: cars drive on it, loops too), `"breaks"`
  (falls apart), `"loose"` (is knocked about, and stands again where it comes to rest), `"look"` (cars
  pass through), `"pickup"` (turns in the air and is had by the car that touches it; there again
  `"after"` seconds, unless `"back"` is false) or `"pad"` (stays: each time a car drives over it).
- `"gives"`, of a pickup or a pad: `"nitro"`, `"repair"`, `"boost"`, `"jump"`, `"gears"` or `"gadget"`
  (`"gadget"`: a gadget's name, or its file's for one of the port's own); `"much"`: 100, or how many
  gears.

`assets/scenery` has 33 (`tools/blender/scenery.py`); the editor offers them under Add, Scenery.

Walls, routes, rivals, medals and cutscenes of a level (`src/game/Port_Walls.c`, `Port_Rivals.c`,
`Port_Medals.c`, `Port_Cutscene.c`; `tools/xdlrs/src/level_play.rs` reads and checks them). The
free-roam worlds have no roads for the game's drivers; the missions on the same streets do, so
those are read from the player's own copy of the game as such a level loads, and none are
shipped. In level.jsonc:

- `"walls"`: `{"name": {"posts": [[x, y, z], ...], "ring": joined up, "keep": "in" (no car gets
  out), "height" (0: nothing gets over), "color", "show": "near", "always" or "never", "opens" and
  "closes": {"variable", "at"}}}`: light no car gets through, a gate with a counter
- `"routes"`: `{"name": {"points", "loop", "oneWay", "speed", "race": the race goes along it}}`, and
  `"roads": "routes"` for the level's own only
- `"starts"`: a start with `"rival": {"does": "race", "race and fight", "fight", "hunt",
  "guard", "roam" or "stand", "speed" (mph), "tough"}`; `"rivals"`: the same for the base world's cars
- `"medals"`: `{"gold", "silver", "bronze"}`, seconds: named in the briefing, told at the win
- `"cutscenes"`: `{"name": {"plays": "start" or {"variable", "at"}, "then": {"variable", "set"},
  "freeze", "waits", "again", "bars", "back": "cut", "glide" or "fade", "shots": [...]}}`. A shot has
  `"seconds"`, `"in"` (as back), `"text"`, and one of: `"views": [{"eye", "look", "fov"}, ...]`, one to
  stand at or more to move through, with `"watches": a car` to keep its eye on; `"rides": a car`, its
  view a place as the car sees it (right, up, ahead); `"orbit": {"around": a car or a place, "radius",
  "height", "from", "turn", "fov"}`. One in mid-level stops time and the cars go on as fast as they
  were; one at the start plays before the briefing, once, not on every retry. The A button twice
  leaves it. Online nobody waits for one: it is passed over.

Live reflections (`src/game/Port_Reflect.c`): a car's shine is one fixed picture per
track, looked up by which way each part faces on the screen. With Reflection on, the car
the camera follows gets its real surroundings instead: the track, the other cars and
the objects nearby are drawn again from the car's place in six directions, wrapped into
the mirror ball the game expects, and handed to it in place of the fixed picture, so
nothing changes in how the car itself is drawn and no renderer needs a shader for it.
Paint reflects more at a glancing angle than straight on; chrome is a mirror. High draws
every direction each frame (the one straight down every fourth), Low two of the six. The
pictures are a fifth of the frame's height a side, 512 pixels at most. One view only: in
split screen, and for the other cars, the shine stays the track's own.

Discord status (off by default: Discord status on the launcher's Settings > Game page,
`discord=on` in `graphics.cfg`; `HWVX_DISCORD=1` or `=0` for one run): the player's
Discord profile shows the game with the mode and track ("Drag Race: Bay Street"), the car
("Driving the Deora II") and the time since it started. It goes to the Discord app on the
same computer (`src/port/discord.c`), which may be started before or after the game or
not at all; the game itself sends nothing over the network for it and needs no Discord
login or key. In multiplayer it says how many play, never who or at what address. The
application it appears as is the build's: `-DHWVX_DISCORD_APP_ID=` with an Application ID
from Discord's Developer Portal (public, not a key; empty builds without a status), or
`HWVX_DISCORD_APP_ID` for one run. `src/game/Port_Presence.c` words it.

Texture packs (`src/game/Port_TexPack.c`) are folders of PNG files drawn instead of the
game's textures. They live in `texturepacks/` in the save folder
(`HWVX_TEXTUREPACKS_DIR` elsewhere). The launcher's Mods page has the pack to use, a
button that opens the folder, and Export textures, which writes every texture of the
game that Play starts (one release's, or the mixed game's) into `texturepacks/_exported`
and makes `My Pack` beside it, an empty pack with a README on filling it (`hwvx
--export-textures` with `--data PATH` or `--mix RECIPE` does the same). A file stands
for the texture its path names: `My Pack/HW_Cars/car_7/1.png` is
`base://HW_Cars/car_7/texture/1`, the id mods and the editor use, on every release's
data (the pairing table in `Port_MixPairs.c`), so one pack does for all of them. A
picture can be any size up to 4096 a side; one with nothing see-through in it takes the
alpha of the texture it replaces. `same.txt` lists the textures the game has copies of,
so that one file changes them all. The files are read on threads of their own
(`src/port/gx_texrep.c`) and the game's textures show until they are ready. Nothing but
the drawing changes, so online play is not affected. `HWVX_TEXTUREPACK=NAME` chooses one
for a run; `HWVX_TEXPACK_SYNC=1` waits for each file (tests).

Car models (`src/game/Port_ModelExport.c`): the Mods page's Export models (`hwvx
--export-models` with `--data PATH` or `--mix RECIPE`) writes every car of the game that
Play starts, the prototype's among them and once more in each of its skins, as a `.glb`
file (binary glTF, its textures inside, the chosen texture pack's where it has them) into `models/` in the save folder
(`HWVX_MODELS_DIR` elsewhere), for Blender or any other 3D program. The parts are named
and placed as in the game at rest; the damaged versions and the farther levels of detail
are left out. Beside them is `Make Icons.py` (`assets/blender/make_icons.py`, built into
the game), a script for Blender 3.6 or newer: it lines a car up as the vehicle select's
pictures have it, with a camera and lights to change, and renders the picture to where
the game looks for it, a texture pack or the skin's own icon. `cars.json` lists each file
and that place, and the README there has the steps.

Car models of your own (`src/game/Port_CarModel.c`): a car of a mod's with `"model": "NAME.glb"`
is drawn with that model in place of the one it is made from, and drives like it. Dropping a
`.glb` on HWVX Editor makes such a mod. The model faces -Y in Blender (File > Export > glTF 2.0,
with Include > Custom Properties), can be of any size (8 to 40 units long is kept, else it is made
19 long) and starts from an exported car or from nothing; the game's cars have 2,400 to 4,800
triangles. What an object is, its name says:

- `Wheel front left`, `Wheel front right`, `Wheel rear left`, `Wheel rear right`: each turns about
  its own middle; without any the car keeps the other's wheels. `Wheel front left stand-in` (and so on)
  is a place only: the wheel of the car it is made from, from the player's own copy, is drawn there as
  large and as wide as the stand-in is.
- `Front left` with `Front left damaged` (and right, and rear): a corner, whole and broken. A corner
  without a damaged one stays part of the body.
- `Headlight`, `Taillight`, `Exhaust`, `Gadget`: empties where the lamps shine, the nitro's flames
  come out and a gadget sits.
- Anything else is the body.

So do the materials' names: `Paint` has the shine over its picture, `Glass` or `Window` is darker
and more of a mirror, `Chrome` is all shine, `Metal` is chrome with its picture on it, anything else
its picture alone (or its base colour). A custom property `shine` (`59595928`: colour and how much)
sets paint's and glass's, and metal's (how bright, and how dark where it mirrors nothing). The wheels'
places, the shadow, what the car is hit on and the lamps follow the model; the distance between its
wheels does not change how it drives; `"patch"` does (`CarAInfo/0`: `maxRpm`, its top speed;
`CarAInfo/0/wheels/0` to `/3`: `friction`, its grip; `CarAInfo/0/collider`: `maxHealth`, its armor;
`CarAInfo/0/hud`: `stats`, the bars the vehicle select shows for speed, armor, grip and stunt).
`"setup"` beside it has the last word on where things are and what it is made of, without another
export: HWVX Editor's Mods page writes it, by dragging markers over the car in its 3D view.
`headlights` and `taillights` (up to two, the left side's), `exhausts` (up to eight), `trails` (where
the nitro's ribbons start, up to four), `gadget` and `topper` are places, `[left, up, forward]` in the
model's own space as large as it is drawn, `[]` for none; `wheels` has `front` and `rear` with `move`,
`size` and `wide`; `materials`, by their names, a `look` (`paint`, `glass`, `chrome`, `metal`, `glow`,
`plain`), a `shine` and a `color`. An exhaust's and a trail's place can have a fourth number, 0.2 to 5:
how large its flame and sparks are, or how wide its ribbon is (1, or left out, as it comes; edition 34).
What it doesn't say is as the model has it. Each exhaust has one
flame, glow and burst of sparks, however many pipes the car it is made from has.
`"skins": "FOLDER"` beside it has the car's skins, each a
folder with a PNG for each picture of the model's in their order (`0.png`) and an `icon.png` for the
vehicle select. A file that can't be read leaves the other car's model, and the log says why.

What a car wears (`src/game/Port_Wear.c`; the select: `src/game/Port_WearSelect.c`): A on a car in the
vehicle select goes on to its rims, topper, flames and trail. Up and down go from one to another, the
row of cars becomes a row of them, the car on the turntable wears the one in the middle, X (Info)
shows them all as a grid, B goes back to the cars. Entry 0 is the car as it comes. What is picked is
kept for each car in `rims.cfg`, `toppers.cfg`, `flames.cfg` and `trails.cfg` (players 2 to 4: until
the game closes), and changes nothing but the look. Each kind is a folder of files, named as they are
to be called: `rims`, `toppers` and `nitro` in the save folder (`HWVX_RIMS_DIR`, `HWVX_TOPPERS_DIR`,
`HWVX_NITRO_DIR=DIR` another), and `extras/` of the same names where the program is.

- Rims (`src/game/Port_Rims.c`): a `.glb` of one whole wheel, tire and all, modeled as a left wheel of
  a car that faces -Y in Blender (its axle along X, its outside at +X). It is drawn in place of the
  wheels of the player's car at their size, a mirror image on the right, on every car: the game's, the
  beta cars and mods' own. The game's wheels have 220 to 390 triangles. None come with the source.
- Toppers (`src/game/Port_Toppers.c`): a `.glb` that stands on the ground in Blender, where a car is 2 m
  wide and faces -Y. The place on the roof is found from each car's shape; an own car's can have an
  empty named `Topper`. It leans with the car on a spring, objects named `Spin...` turn, and it steps
  aside while a gadget is on the roof. `assets/toppers` has 22 (`tools/blender/toppers.py`).
- Nitro (`src/game/Port_Nitro.c`): a `.jsonc` with a `"flame"` and a `"trail"`, each with `"colors"`
  (outside, ring, middle), or `"cycle"` (seconds once through all colours), and a `"picture"` of its
  own. The game's flames are painted red, yellow and white; those become the look's three colours, so
  nothing of the game's is in the file. `assets/nitro` has 18 (`tools/blender/nitro.py`).

A rim or a topper has a PNG of the same name beside it for the menus (384 x 256, see-through behind).
Materials are named as a car model's. `HWVX_RIMLOG=1` logs each car's wheels.

Gadgets of your own (`src/game/Port_Gadgets.c`, whose first lines tell everything a file can say): a
`.jsonc` and a `.glb` in `gadgets/` of the save folder, or `extras/gadgets/`, are one more in the
gadget select, the battle's weapon list and "any weapon" pickups. The file has how many shots, what
they do (straight, homing, thrown, bouncing, dropped behind, going off near a car, a blast) and how
they look and sound. The model is stiff parts; clips named `equip`, `fire` and `stow` move them, and
without any the gadget grows out of the roof and kicks, objects named `Spin...` turn while it fires,
`Slide...` jump back, and an empty named `Muzzle` is where shots leave from. `assets/gadgets` has six
(`tools/gadgets`), built into the program. Their sounds are mixed from the samples of the game's own
gadgets, out of the player's copy (`assets/gadgets/fx/mixes.jsonc`, `src/game/Port_GadgetSounds.c`).
Online play has none of them.

Versions (`src/port/versions.h`, `tools/browser/src/versions.rs`): the game and the editor count what
the game understands of what the editor writes, the edition. The editor hears it from the game it
runs, and from `played-with.json`, which the game last played leaves in the save folder; it says when
that is older or newer than itself. The game finds the editor's in `edited-with.json` there and says
so in the launcher. A level or a mod can have `"needs"`, the edition without which some of it is
missing. Raise `PORT_EDITION`, and `EDITION` in the editor, when the game learns something new.

Gold gears and the shop (`src/game/Port_Gears.c`, `src/game/Port_Shop.c`,
`src/game/Port_ShopScreen.c`): a car the player disables in an Adventure mission leaves gold gears on
the road. Driving through one adds it to the save's; they lie 45 seconds, and those left when the
mission is won are the player's too. The One Player menu's Shop, there when something is for sale,
sells what `shop.jsonc` lists, which stays locked until it is bought:

```jsonc
{
  "format_version": 1,
  "gears_per_car": 3,
  "wares": {
    "rim/PR5 VX": 25,
    "topper/Top Hat": 10,
    "nitro/Hearts": 12,
    "skin/MS-T Suzuka/Techno": 40
  }
}
```

Rims, toppers and nitro looks show in the shop (the shoulder buttons go from one to another) and, with
a padlock and their price, where they are picked; a skin's price is its hint on the vehicle select. What isn't listed is free. The
player's own `shop.jsonc` in the save folder is used first, else `extras/shop.jsonc` where the program
is (`HWVX_SHOP=FILE` names another); `assets/shop` has one for 46 rims, 18 toppers and 14 looks, and the shop's picture of a
gear (`extras/shop/gear.png`). The gears and what they bought are kept for each save in
`garage.jsonc`. The game's cheat for all cars opens everything. Testing: `HWVX_GEARS=all` has cars
drop them in every one-player mode, `HWVX_GEARS=rain` also drops some ahead of the car.

Engine sounds (`src/port/enginesnd.c`, `src/game/Port_CarEngine.c`): the game gives a car two
short loops, its engine and its idle, and plays the idle at up to three and a half times its
pitch. The port has a motor of its own for each of the 36 cars (`assets/engines`, built into
the program; `tools/engines` makes them): recordings at seven engine speeds, throttle open
and shut, blended by the car's revs and the pedal and read by one crank angle, so that they
don't beat, don't repeat audibly and are never played far from their own pitch. The revs are
the game's, gears included, through a flywheel; the throttle shuts for a moment in a gear
change; held on the start line, the engine revs. Turbo cars whistle and let off pressure, and
some pop in the exhaust when the driver lifts. The three jet cars have a turbine over their
motor, which spools up behind the pedal, runs on through the gear changes and is loudest on the
turbo. Where a car is heard, how loud and at what
shift in pitch as it goes past stays the game's. Engine sounds on the launcher's Settings >
Audio page (`enginesounds=new|original` in `graphics.cfg`, `HWVX_ENGINESOUNDS=1` or `=0` for
one run) goes back to the game's loops. A mod's own car has those of the car it is made from, or,
with `"engine"` in its entry, a motor: `"engine": "Muscle Tone"` that of a car of the game's, or a
file or folder of the mod's, an `.ogg` as `tools/engines` makes them or recordings as below.

Your own recordings: a folder `engines/<Car>/` in the save folder (or in `extras/` where the
program is) replaces that car's, with files named `idle 900.wav`, `on 3000.wav`, `off
3000.wav`: `on` with the throttle open, `off` with it shut, the number the engine speed they
were recorded at, `.wav` or `.ogg`, each cut to loop. As few as one will do; three or more
speeds from idle to the red line, 1.3 to 1.5 times apart, sound best. `jet 9000.wav` is a
turbine's: without any of the others it runs over the car's own motor.

Hidden pickups and locked skins (`src/game/Port_Collect.c`): the item archive has gears and
keys in five colors each (gold, silver, blue, green, red), most of them unused by the game's
levels. `collectibles.jsonc` puts them where it likes and says which skins stay locked until
they are found:

```jsonc
{
  "format_version": 1,
  "pickups": {
    "silver-key-1": {"level": "Challenge 4", "item": "silver key", "pos": [4875, 1, -569]},
    "gold-gear-1": {"level": "Crankshaft Bay", "item": "gold gear", "pos": [1840, 427, -4690]}
  },
  "skins": {
    "MS-T Suzuka/Techno": {"find": "silver-key-1"},
    "Twin Mill 2/Gold": {"find": "gold gear", "count": 10},
    "Jaded/Night": {"find": "gold gear", "count": 5, "level": "Crankshaft Bay", "hint": "Search the bay"}
  }
}
```

A level is named as the game's menus have it ("Mission 3", "Challenge 4", "Desert Race",
"Turbine City", "Monument City") or, for a mod's track, by that track's name. `find` is one
pickup's name, or a kind and how many (`level`: only there). On the vehicle select a locked
skin shows its name and how it is opened (`hint` replaces that line), and the car keeps the
skin it wears. A skin in no rule is never locked, one whose pickups don't exist isn't
either, and a `count` higher than there are asks for all of them. The pickups are in
one-player levels only, not online, for the player's car only, and no part of a mission's
goals. What was found is kept for each save in `collected.jsonc` in the save folder and
saved at once, as other unlocks are; the game's cheat for all cars (`HWVX_CHEATS=1`) opens
every skin.

Without a list nothing is placed or locked, and none comes with the port. The player's own
`collectibles.jsonc` in the save folder is used first, else `extras/collectibles.jsonc`
where the program is (`HWVX_COLLECTIBLES=FILE` and `HWVX_EXTRAS_DIR=DIR` name others).
`extras/skins/` holds skins shipped with the program, laid out as the player's own `skins/`
folder, whose skins win over a shipped one of the same name. To place pickups, turn on Place
collectibles on the launcher's Settings > Game page (`collectedit=on`, `HWVX_COLLECTEDIT=1`)
and play a one-player level: F5 picks the kind, F6 puts one where the car is, F7 takes the
nearest away. The list in the save folder is written each time. While it is on every pickup
of the level shows, picking one up says its name, and nothing counts as found.

Challenges and battle arenas of the port's own (`src/game/Port_OwnLevels.c`): each is one
small file, `levels/*.jsonc` in the save folder, and plays in one of the five free-roam
worlds. The Challenge and Battle selects list them after the game's own, with the game's
intro box, start lights and result screens. Two are built in (`assets/levels`): Cold Start, a
checkpoint run, and Crater Ring, an arena, both in Burnout Glacier. More can go to
`extras/levels/` where the program is; the player's own file wins over one of the same name.

```jsonc
{
  "format_version": 1,
  "kind": "challenge",                      // or "arena"
  "name": "Cold Start",
  "world": "Burnout Glacier",               // or Monument City, Turbine Sands, Crankshaft Bay, Underworld
  "text": "Reach every checkpoint before time runs out",
  "time": 65,                               // seconds; without it, no limit
  "medals": {"gold": 36, "silver": 42, "bronze": 50},
  "after": "Challenge 3",                   // locked until that is won: a challenge, a mission or another of these
  "start": {"pos": [-2382, -166, -2645], "turn": 208},
  "checkpoints": [{"pos": [-2016, -147, -2958], "size": 26, "time": 5}],    // time: seconds it adds
  "pickups": [{"item": "gold gear", "pos": [-2147, -147, -3259]}],          // gears: all are needed to win
  "any_order": true, "keep_health": 75, "air_time": 10, "stunt_points": 3000
}
```

An arena has `starts` (two or more, the player's first), `pickups` (a weapon's name, `any
weapon`, `armor repair`, `bonus points`; `back`: seconds until it returns), `edge` (posts in a
ring, joined by a wall no car gets through) and `ways` with `links`: where its rivals can
drive, which most free-roam worlds have no data for. Best times and medals are kept for each
save in `records.jsonc` in the save folder. They are for one machine, two players on one
screen included: online they are locked.

The level maker makes them without editing a file: Level maker on the launcher's Settings >
Game page (`levelmaker=on` in `graphics.cfg`, `HWVX_LEVELMAKER=1`), then a one-player Joyride.
F4 goes through that world's levels, a new challenge and a new arena; F5 picks what to put
down (start, checkpoint or edge post, each pickup), F6 puts it where the car is, F7 takes the
nearest away, F8 opens the settings (F5 the next one, F6 up, F7 down; the name is typed), and
Shift turns F4 and F5 round. F9 drives the challenge or fights in the arena, and F9 again goes
back to making it. The first drive that wins sets a new challenge's medals and its time limit.
While an arena is open in the maker, its rivals learn the way wherever the car drives. Every
change is saved at once, a built-in level's as the player's own copy.

The menus match across the three releases' data: every main menu has One Player,
Multi-Player, Load Game, Save Game, Options, Extras and a way out with a confirm
screen - "Quit Game" (the game's own Confirm Quit screen) on GameCube and PS2 data,
the PC's own "Exit to Desktop". Options has Graphics everywhere, and Multi-Player
opens Online or Local. The PC release has no multi-player screens at all; the port
builds them from its One Player screens, with a two-player split car select made
of two strips of its car select. The PC's data has no multi-player drag race
worlds, so on it Multi-Player offers Battle (and Online Joyride) only. All of it
is built from the loaded release's own menu data at load time, nothing taken from
another release (`src/game/Port_Menu.c`; `docs/menus/README.md` in the editor
repository has what each release's menus are).
`mainmenu=original` in `graphics.cfg` (or `HWVX_ORIGINAL_MAINMENU=1`) keeps the
main menu exactly as the release has it - on GameCube and PS2 data without Quit
Game (close the window to quit), on PC data without Multi-Player, and with
Multi-Player going straight to the game's own screen; the other menu changes stay.

Options also has **Handling**: Normal, or PC Mode 2, the PC release's third car
handling (`CarAInfo.driveMode` 2), which its code has but no car in any release's
data uses and no release lets you pick. In it the gas runs up through the gears
with a kick on every upshift, the brake slows to a stop, Brake held at a standstill
reverses (a port addition: none of the controller layouts has the mode's own reverse
button), the power slide button is a handbrake, steering follows the stick at once
but less the faster you go (none from about 180), turbo never runs out, and the AI's
cars drive the same way. It is kept in the save with the other settings; demos and
online play always use the cars' own handling (`src/game/CarA_HW.c`).

Battle Options (One Player's and Multi-Player's) starts with Gadgets on **Random**
and Item Respawn on, and has a **Weapons** row: a screen listing the item select's
12 weapons, each On or Off (six a page, a Page row). Where a battle rolls a random
weapon it picks among those left on; a spawn point whose every weapon is off stays
empty; weapons a level sets itself (Gadgets: On) are never filtered. The choice is
kept in `battle.cfg` beside `graphics.cfg`; online, the host's applies to everyone
(`src/game/Port_BattleItems.c`, the screens in `Port_Menu.c`).

A Battle now holds 32 cars at once: the Opponents row goes to **31** and the Score
row's kill target to **99** (`PORT_AI_MAX`, `Port_BattleAI.h` - every extra store is
appended after the retail pools, which keep their offsets, so the layout asserts
hold; the world's last AI spawn tile repeats to fill the round's tiles). Each AI
tile takes a different car, dealt from a shuffled content registry - 33 retail
cars, 36 on the prototype ISO (`State_ProgressionManager.c`) - and every car, the
level's own tiles and the repeats alike, follows the level's start-line hold and
go release (`ActionVehicleChangeControl`, `Port_BattleControl.c`) and stops again
when the round is over. The round screen pages its four rows through all 32
players, 3 s a page, as the online summary pages players 5-8
(`Port_RoundScreen.c`). Over 8 cars the substep budget and the fall guard are
implied (`src/game/ThingManager.c`, `Port_FallGuard.c`; the ceiling study is
`docs-pending/battle-car-ceiling.md`).

Saves: there's no memory card on PC, so the GameCube's card screens are
skipped: the startup card check, the Slot A/B picker (saves always go to the
save file), the "do not touch" loading/saving notices and the card warnings
(error screens still appear if loading or saving fails). The most recent save
loads at startup, and leaving Options after changing a setting autosaves over
the save in use (or makes one) instead of reminding you to save.

JSON saves (`HWVX_SAVES=json`, off by default for now): the game's save goes
to `<pref>/saves/default/hwvx.json` instead of the emulated memory card, as
readable JSON keyed by id (`"base://HW_Cars/car_5": {"unlocked": true}`), so
saves survive content being added or renumbered (docs/xdl-format §11 in
HWVX-X-FILE-EDITOR). Each write goes to a `.tmp` file first and is renamed
over the save, so a crash leaves the old save whole; the last five saves are
kept (`hwvx.1.json` newest ... `hwvx.5.json`), each ending in a sha256 line.
A save that won't parse or fails its hash is skipped for the newest good
backup, with a line in the log; nothing is reset. You may edit a save: delete
its sha256 line afterwards, or it reads as damaged. The first time, an
existing `memcardA/hwvx.sav` is imported (and kept). The game's Delete moves
the files to `saves/default/deleted/`. Code: `src/game/Port_Saves.c` (the
store), `Port_SaveFormat.c` (the format), `Port_SaveIds.c` (index to id);
`tools/savetest.c` tests it.

Importing saves from any release: the launcher's Saves page, **Import saves...**, takes
one or more files and shows what they would add before anything is written:

| release | files |
|---|---|
| GameCube | Dolphin `.gci` exports (`GHWE78` `hwvx`), raw card images (`MemoryCardA.USA.raw`), the port's own `memcardA/hwvx.sav` |
| PC | `My Documents\VelocityX Saved Games\velocityX` (no extension: pick "All files") |
| PS2 | PCSX2 card images (`.ps2`), the save file `BASLUS-20412` itself, `.psu` exports; not `.max` (Action Replay MAX: export as `.psu`) |

Each save goes into your save of the same name, else into a free slot as a
new save. Nothing is taken away: an unlock in either counts and the higher
value wins; the script values come as a set from whichever save is further
on; your save's name, chosen car and settings stay. The PC and PS2 start with
cars 0-2, which a GameCube player gets from the GBA link, so the preview
leaves them out unless you tick "Add cars 0-2 too". "Saves:" picks one save
only. The files you import are only read, and your save before the import is
kept as `hwvx.1.json`. Code: `src/game/Port_SaveImport.c`; tested by
`tools/saveimporttest.c` with the example saves of all three releases.

Renderers (`--renderer`): through SDL_GPU `d3d12` (the default on Windows),
`metal` (the default on macOS) and `vulkan` (the default on Linux and
Android), and `opengl` (OpenGL 3.3 core). The launcher's Settings > Display >
Renderer keeps a choice in `graphics.cfg` (`renderer=auto|opengl|vulkan|metal|d3d12`),
listing Auto and the renderers that start on this machine (OpenGL when a 3.3 core
context can be made, an SDL_GPU driver when SDL finds a device for it; Vulkan on
macOS only with MoltenVK installed, e.g. `brew install molten-vk vulkan-loader`).
`--renderer NAME` or `HWVX_RENDERER=NAME` wins for one run and is not saved. A
renderer that can't start (no driver for it, an old GPU) falls back to Auto, then
to OpenGL (none on Android), with the reason in the log. CMake's
`HWVX_DEFAULT_RENDERER` builds in another default for Auto.
F11 or Alt+Enter toggles fullscreen. Saves go to SDL's per-user preferences
folder (`memcardA/*.sav`, or `saves/` with `HWVX_SAVES=json`);
`HWVX_PREF_DIR=dir` uses another folder for everything kept there (saves,
`graphics.cfg`, `sources.cfg`, the `.xdl` cache), for testing.

Controls: any SDL-supported gamepad (A/B/X/Y by position, triggers = L/R,
right shoulder = Z), or the keyboard as player 1, with the PC release's
controls (recovered from its executable, see `src/game/Port_Keyboard.c`):
Up accelerate, Down brake/reverse, Left/Right steer, W/S stunt flip
forward/backward, A/D strafe/stunt roll, Shift power slide, Space fire,
Ctrl change weapon, ` (grave) change camera, Escape pause. In menus: arrows,
Enter to accept, Escape to go back, X for the X button (the vehicle select's grid),
Page Up / Page Down for the shoulder buttons.

The select screens are quicker to get around than the release's
(`src/game/Port_CarGrid.c`). In every one the shoulder buttons or triggers jump along
the strip (5 at a time, fewer in a short one), and holding left or right speeds up; the
cars it passes aren't loaded. In the one-player vehicle select the four stats always
show, and the button that showed them (X, "Info") opens a grid of every car instead,
sized to fit them all (past 78 at 16:9, 70 at 4:3, it scrolls): the d-pad or stick
moves, A goes back to the turntable at that car, B or the button again back to the one
it was at. Cars still locked say how to get them. The cursor is the strip's own
selection, so the save, the unlocks and what a race is given are as before.

In a race the right stick looks around the car (`src/game/Port_OrbitCam.c`): held to
the left or right, the camera swings quickly round that side to nearly the front of
the car (150 degrees; out to the side in the views from the car), and swings back
when it is let go; up and down tilt the view a little. Pressing the stick in changes
the camera. This is
for controller layouts that have Change Camera on the right stick, or nothing; one
that steers or fires with it keeps that. The launcher's Settings > Controls has it as
Right stick; `orbitcam=off` in `graphics.cfg` (or `HWVX_ORBITCAM=0`) gives the stick
back its GameCube job, changing the camera.

Button prompts follow the device (Button prompts in the launcher's Controls,
`prompts=` in `graphics.cfg`, `--prompts NAME` or `HWVX_PROMPTS=NAME` for one run:
`auto` (default: the controller or keyboard last pressed, per player), `original`
(the release's own art), `xbox`, `ps` (or `playstation`), `switch`, `keyboard`).
Auto follows the device last pressed on each port (a button, or a trigger past
half way; sticks don't count); port 1 shares the keyboard and the first pad, and
before any press shows the first pad if one is connected. A pad's style comes
from its type (PS3/4/5 → PlayStation, Switch Pro and Joy-Cons → Switch, a
GameCube adapter → Original, others → Xbox), and each glyph is the label SDL
gives the button the game reads (confirm SOUTH, back EAST, details WEST), so a
Switch pad shows B for confirm. In split screen each interface follows its own
pad; the menus, read by every pad, follow the device last pressed anywhere. The
release's atlases are recognised by a perceptual hash when a pack loads, and
the three cells interfaces show are swapped at draw time
(`src/game/Port_Prompts.c`); the controller page's pad picture stays. Tests
that compare frames pin `HWVX_PROMPTS=original`. The glyphs are
"The Meritite Union's Input Prompts" (CC0; `assets/prompts/README.md`);
`xdlrs prompts inventory GC PC PS2` lists the releases' atlases and every
interface that shows them.

Mouse steering, the PC release's (off by default: turn it on with Mouse
steering on the launcher's Settings page, `mousesteer=on` in `graphics.cfg`,
or `HWVX_MOUSESTEER=1`; `=0` turns it off): in a race the mouse is captured
and steers as the PC's did - a move of more than 4 pixels in a frame (at 60
FPS; scaled at other rates) pushes the stick fully that way (101) for that
frame, left/right steering and up/down the stunt flips - and the left button
is the pad's A, the right X (gas and brake in the default controller layout).
There is no sensitivity setting, as on the PC. The mouse is let go in menus,
in the pause menu, during mission screens and when the window loses the
focus; demos and input playback ignore it. Testing:
`HWVX_MOUSE_INJECT="dx,dy,btn*frames;..."` plays mouse moves and buttons
(`-`, `l`, `r`, `lr`) from the first frame the mouse is captured, without
taking the real mouse (`src/port/pad.c`).

The substep budget (off by default: Substep budget on the launcher's Settings
page, `substeps=on` in `graphics.cfg`, or `HWVX_SUBSTEPS=1`; `=0` turns it off;
and on by itself in a round with more than 8 cars, which is more than a retail
round has - its four player slots with its three AI
opponents, or one player with the six AI tiles a Battle world offers) is for
how the original's frame loop shares its work: a frame is advanced in
sub-steps, one contact settled per sub-step, and the release caps a frame at
102 of them for the whole world. One car clipped out of bounds - or a pile-up
- spends those 102 on its own zero-time contacts, and the frame ends for every
car at once: all cars stop moving while the loop keeps running (a jam like the
Atom Blaster launch, `docs-pending/atom-blaster-oob-jam.md`, scaled to a
Battle: `docs-pending/battle-car-ceiling.md` measured 598 of 3,000 frames
running out at 15 AI). On, each thing gets its own 12 contacts - the same
share the release's 102 gives each of its 8 cars - and the frame's shared cap
becomes 12 times the things that move, so a wedged car spends only its own
share and every other car keeps its sub-steps (`src/game/ThingManager.c`).
Off, the collision code is the release's exactly, which is what the attract
demo and the frame-identical tests run against.

The fall guard (off by default: Fall guard on the launcher's Settings page,
`fallfix=on` in `graphics.cfg`, or `HWVX_FALLFIX=1`; `=0` turns it off, and the
same more-than-8-cars rule as the substep budget) is for the other half of the same
glitch, and for a hole that is in the original game on its own. The only way
the game brings a car back is a record in the level's data: a Teleporter with
flag bit 4, a "kill plane", is one height and a destination, and a car below it
takes its damage and is moved. Half the worlds have none - Underworld has no
teleporters at all, and neither do five of the Battle arenas - and below the
terrain grid there is nothing to stop a car: the grid answers a square outside
itself with an empty cell. So the car falls, with gravity added every frame and
no terminal speed anywhere, and since its health never reaches 0 nothing
releases it and no respawn timer starts: it falls for the rest of the round
with the camera behind it. On, a car below the bottom of its world's collision
grid, or 10,000 units from its centre (the distance the game's own plane code
calls gone), is put back on the tile it started from: stopped, damaged by 100 as
a plane would (never below 1, so it is never a kill for the other side), its AI
path dropped so it finds a new one. The line is placed 256 units under the
lower of the world's terrain bottom and its own lowest kill plane, so the
levels that do have a plane keep using it - in one of them (world3l3) the plane
sits 568 units below its own terrain grid, which is why the terrain alone is not
enough. Checked over all 57 worlds of the release:
no start tile or nav point sits below the line, the tightest being 245 units of
clearance (`bat7_l1`). `src/game/Port_FallGuard.c`.

## Layout

| Path | What |
|------|------|
| `src/game/` | Game sources imported from the decomp, patched for portability |
| `src/game/include/game_protos.h` | Generated: one prototype per game function |
| `src/game/include/Thing.h`, `Collision.h`, ... | Shared game structs (see "Game structs") |
| `src/port/` | Platform layer replacing the Dolphin SDK |
| `src/port/port.h` | Fixed-width types, endian helpers, 32-bit handles |
| `src/port/sdk.h`, `gx.h` | The SDK API surface the game uses |
| `src/port/gx_render.h` | Renderer interface; `gx_gl.c` (OpenGL) and `gx_sdlgpu.c` (SDL_GPU) implement it |
| `src/port/net.h`, `net*.c` | Online play transport (see "Online play"), driven by `src/game/Port_Online.c` |
| `src/port/shaders/` | Shader sources (GLSL), shared by every renderer |
| `src/port/gx_shaders.h` | Generated: the shaders as GLSL, SPIR-V, MSL and DXIL |
| `tools/` | Import and rewrite scripts (below) |

## Porting notes

### 64-bit hosts: pointers in 4-byte slots

The game stores pointers in 4-byte fields everywhere: asset files are loaded
as raw blobs with 32-bit pointers patched in place, and code walks structs by
byte offset (`*(u8 **)(car + 0x2C)`). On 64-bit hosts a pointer no longer fits,
so such slots hold a **handle** instead:

- memory from the game heap: `0x80000000 + offset` into the port's arena
  (so alignment arithmetic on the value still works, as on the GameCube);
- anything else (statics, functions, host objects): an entry in a registry,
  allocated on first use.

Conversions are explicit in the code:

| Macro | Meaning |
|-------|---------|
| `PTR(h)` / `HND(p)` | handle → pointer / pointer → handle |
| `P(Type, h)` | typed `PTR` |
| `SLOT_LOAD(T *, addr)` | read a pointer from the 4-byte slot at `addr` (was `*(T **)addr`) |
| `SLOT_STORE(addr, p)` | write a pointer into the slot at `addr` |
| `PTR32(T)`, `FPTR32(R, (A))` | a pointer *field* in a game struct (4 bytes) |
| `GETP(x->f)` / `SETP(x->f, p)` | read / write such a field as a typed pointer |

`PTR32` fields are unions, so any use that bypasses `GETP`/`SETP` (pointer
arithmetic, comparison, assignment) is a compile error rather than silent
integer math on a handle.

The build makes `-Wint-to-pointer-cast`, `-Wpointer-to-int-cast` and
`-Wint-conversion` errors, so every place that squeezes a pointer into an
integer, or the reverse, has to go through these.

### Game structs instead of offsets

The decomp reaches into objects by byte offset (`*(u32 *)(thing + 0x74)`).
Those are being replaced by structs in `src/game/include/`, one shared
definition per object, with `_Static_assert` on every known offset so a
wrong layout fails to compile:

| Header | What |
|--------|------|
| `Thing.h` | `Thing`, the 0xAC-byte header of every game object (velocity, transform, flags, slaves, vtable, list links); `ThingVSlot` + `THING_VFN` for vtable calls; `DebrisParams` |
| `Collision.h` | `CollisionOBox` (the pooled oriented box), `CollisionInfo` (a contact) |
| `ItemThing.h` | pickups: `ItemThing`, `ItemRecord`, `ItemParams` |
| `CarA.h` | cars, players, `MotionState`, cameras |
| `World.h`, `Trigger.h`, `ThingManager.h` | the world (tiles, teleporters, volumes, quads), triggers/actions, thing pools |
| `AI.h`, `Nav.h`, `Creature.h` | AI drivers, nav points, creatures |
| `Projectile.h`, `Debris.h`, `AttachThing.h`, `Destructible.h`, `KeyState.h` | weapons and effects |
| `Interface.h`, `Particle.h`, `WildCard.h` | menus/HUD (interfaces, their objects and definitions), particles, wildcard racks |
| `Gfx.h` | render window and state, geometry, queued 2D rectangles (`GDLRect`) |

Conventions:

- An object kind embeds the header as its first member: `Thing base;`
  (`Destructible`, `ItemThing`, `TracerThing`...); pass `&x->base` (or the
  object itself) where a `Thing *` is wanted.
- The world transform is `Vector4 mtxRows[4]` inside `Thing` (a `Matrix4`
  member would pad the struct to 0xB0); use `THING_MTX(t)` for the matrix and
  `t->pos` / `t->axis[i]` for its rows.
- Vtable calls: `THING_VFN(t, THING_V_MOVE, void (*)(Thing *))(t)`, not
  `SLOT_LOAD(void *, vtable + 0xC)`.
- Name a field only from what the code does with it; keep `unkXX` / `padXX`
  (with the offset in the comment) when that isn't clear. Note quirks of the
  original rather than fixing them, and mark deliberate deviations with
  `port:` (e.g. a value the original read from an uninitialised register).
- After changing signatures, regenerate `game_protos.h`
  (`hwvx-decomp gen-protos`).
- After giving a pointer field a struct type, run `hwvx-decomp check-ptr-offsets`:
  leftover `GETP(x->field) + 0x24` byte offsets would now step whole structs
  (this caused an integer division by zero, SIGFPE on x86 Linux, that ARM64
  silently ignores; `-fsanitize=integer-divide-by-zero` catches those on a Mac).
- `hwvx-decomp offsets-to-fields` rewrites a function's byte offsets into field
  accesses from the layouts clang computes (`-Xclang -fdump-record-layouts`);
  read its diff, since it trusts the variable types it is given.

Status: every game file uses structs. `hwvx-decomp check-ptr-offsets --bytes`
lists the byte offsets still used as struct accesses; it reports only
`data_gen.c` (generated tables) and `Port_Swap.c` (which walks raw big-endian
pack data on purpose). Some globals are still declared as byte arrays in
`data_gen.c` and given their type by a `#define` in the function using them.

Shared layouts live in the headers: `Thing.h`, `CarA.h` (cars, players),
`Motion.h` (animated models and `MotionState`), `World.h`, `Collision.h`,
`AI.h`, `Creature.h`, `Gfx.h` (render window and state, geometry),
`Shader.h`, `Voice.h`, `IT.h`, `SoundSequence.h`, `Interface.h`, and the
rest of `common.h`. Before writing a local `typedef struct` view of an
object, check whether one of them already has it.

Restructured functions no longer match the decomp text, so
`hwvx-decomp import --merge` will conflict on them; resolve those by hand.

### Big-endian data

GameCube data is big-endian. Loaders byte-swap known formats on load
(`BE16`/`BE32`, `Port_SwapArray*` in `port.h`). Sound samples are kept in
host order whichever release they come from: the GameCube's PCM16 sound
effect and song-bank samples are swapped as their pack loads, the PS2's
SPU-ADPCM ones decoded to PCM16 (`src/game/Port_Data.c`, `Port_PS2.c`), and
the mixer reads plain `s16` from ARAM.

### Threads

GameCube threads are cooperative on one CPU and the game relies on that. Each
OS thread is an SDL thread, but game code runs under one "giant lock" that is
released only where a GameCube thread would block (vsync, DVD, messages), so
the streaming loader runs while the main thread waits for retrace, as before.

### Menu rows, options and code variables

Menus are data: an `InterfaceHeader` with its objects, variables and events
lives in a pack, and `InterfaceManager` runs it (`src/game/include/Interface.h`
documents the structs, `InterfaceManager_Update` is the frame loop). A port
screen is a *copy* of that table made when the interface is created
(`Port_MenuPatch` ← `InterfaceManager_Create`, `src/game/Port_Menu.c`): the
pack is mapped read-only, nothing may be edited there.

A selectable row (Difficulty, Sound Mode, Music, SFX, ...):

- objects `label`, `value`, `arrow left`, `arrow right`; in the Options screen
  (40 objects) they start at 19, 23, 27 and 31, so row *n* is at
  `19 + 4*n` and its value at `20 + 4*n`. Difficulty/Sound are label text +
  value text; Music/SFX are label image + value image.
- `record` (`IfaceRecord`) drives selection: `id`, `next[4]` =
  up/down/left/right (0: stop there, the port re-rings these when it respaces
  rows), `steps`/`numSteps`, `events`.
- d-pad in `InterfaceManager_Update`: presses at 1532-1535, `steps` applied at
  1537-1568 (`vars[step->var]` += `val[dir]`, or = when `set[dir]`; wrapped
  into the variable's min/max at 1561-1564), then variables whose code variable
  id is `0x1F6` are re-read from the game settings (1569-1590), then the
  record's events run (1607), then `next[]` moves the selection (1624+). Left
  and right never move the selection on this screen: they change the row's
  value, either through a step (Difficulty: `var 0`, Sound: `var 3`, both
  `val = {0,0,-1,1}`, `set = {0,0,0,0}`) or through the event itself
  (Music/SFX: no steps, four events - 13 and 14 each have a def of type `0xB`
  plus a def of type `0x16`/`0x17` whose `delta` (-10/+10) changes the volume
  code variables `0xCF`/`0xD0`).
- events: event types 13/14 are the left/right presses and 15 is A; each
  event's def says what happens. Def type `0xB` runs the action list its
  `target` points at, and `IfaceActionList` type 2 with an `IfaceCodeVar`
  writes the row's variable into a game code variable - which is how the
  Graphics rows apply their setting.
- variables (`IfaceVarList`): Options has 4 - 0 difficulty (code var 200/0xC8,
  min 0 max 3), 1 the selected row (type 3, min 1 max 6), 2 type 1 / update 0
  (code var 106/0x6A), 3 sound mode (code var 214/0xD6, min 0 max 1). The port
  appends 4 = vsync and 5 = max fps by cloning 3, and `SetCodeVar` retargets
  the code var id and min/max - every row whose value is a variable needs
  that, not only the row whose events are rewritten, because both the creation
  sync (1491-1531) and the step wrap read it.
- the value shown: `IfaceText` with `listMode` 1 shows
  `GETP(list->texts)[vars[list->var]]` (clamped, 3349+), so a row can display
  names the port made up - `Port_GfxOptionName` - as long as the object is
  `type = IFACE_DEF_TEXT`, `role = 9`. The gate at 3349 wants the *live*
  `kind == 5` (`IFACE_KIND_TEXT`, which `InterfaceManager_AddObject` gives a
  def of type 1) and `listMode == 1`; the string is only re-set when
  `idx != obj->listIndex`, which starts at -1, so the first update always
  shows the list entry.
- how an object comes to life (`InterfaceManager_AddObject`, 591-752, run for
  *every* def of the header including hidden ones): def type 0 -> `kind`
  0/2/1 by `sub->type` (plain image, geometry, texture anim); def type 1 ->
  `kind = 5`, `data = sub`, `fontId = InterfaceManager_AddFont(sub->font)`
  and the initial text from `sub->strings`. `AddObject` dereferences
  `def->anim` unconditionally (633) - a def with a null anim kills the
  interface. `IFACE_DEF_*` and `IFACE_KIND_*` are different enums; text is
  def 1 but kind 5.
- the Music/SFX value objects (28/32) are `type = 0` images with role
  103/102, and for those roles the engine ignores text entirely: it fetches
  code var `0xD0`/`0xCF` (3269-3275) and uses it as the animation delta that
  stretches the bar. To make such an object show text, copy the Display row's
  value object (24: `role = 9`, `type = 1`) - anim (in the port's `AnimCopy`,
  with the position key raised to the new row height), `stateIndex`,
  `states`, `anchor`/`anchorX`/`anchorY` - or the text lands in the wrong
  place and colour. The pack's own shapes (dumped over the blob with
  `tools/xgc_inspect.py`, since removed; git history keeps it): 24 role 9 text, active 0, 2 states (type 0 and 1),
  `anchorX = 1`; 28 role 103 image, 1 state, a 2-key scale track whose first
  key is `(0.0, 16.0)` - the bar starts at width 0 and the engine stretches
  it by the volume - `anchorX = -1`; 32 role 102 image, 2 states (type 0 and
  **2**); all three `stateIndex = {-1 x6}` and condition lists
  `type = 1, count = 0` (no conditions: always visible), while the arrow
  defs (25/26/29/30/33/34) each carry one `type = 1` condition whose `value`
  is the row's record id - arrows that only show for the selected row.

Pack offsets, if the tables need re-deriving: menu pack `HW_IPack.xgc` entry 5,
main menu header at blob `0x6ECC60` (26 objects), Options header at blob
`0x85BB40` (40 objects, vars at `0x85DE20`); find them again by searching for a
header with 40/26 objects whose object 16/10's text is "Controller"/"Main Menu"
(`tools/xgc_inspect.py` did that search; it was removed, git history keeps it).

The Gamma and FOV rows keep the volume look instead: `AddBarRow` copies the pack's
Music row (objects 27-30) to objects 40-47 of the Graphics screen, with its bar.
The bar's role (`PORT_ROLE_GAMMA_BAR`, `PORT_ROLE_FOV_BAR`) says which code variable
stretches it, as 102/103 do for the volumes; the 0x16 events become
`PORT_EVENT_SLIDER`, whose `id` is that code variable (`delta` stays -10/+10, clamped
to 0..100); and the arrows' conditions get the row's own record id, or they would
only show on Music's. The bars take effect at once and are saved in `graphics.cfg`
with the rest. Gamma is a power on each colour in the display copy
(`present.frag`, `GL_DrawGamma`), so it covers everything but `HWVX_DUMP`'s frames;
FOV scales the view of the driving camera, `Camera_UpdatePosition` mode 30, leaving
scripted shots alone.

The volume fix for the two cloned rows lives in `SetActions`: every event def
of type `0xB`, `0x16` or `0x17` is retyped to `0xB` with `delta = 0` and
`target` the port's own action list, a row whose copied record had no step gets
a port-owned `IfaceStep` (`var = 4`/`5`, `val = {0,0,-1,1}`, `set` all 0), and
`SetCodeVar` covers vars 4/5 (`PORT_CODEVAR_VSYNC`/`PORT_CODEVAR_MAXFPS`,
max = option count - 1), so left/right there can no longer move the volume
code vars `0xCF`/`0xD0`. Verified in the menu: the rows cycle, up/down rings
the four rows, and leaving the screen applies and saves - correctly even after
the screen was closed and reopened, because the live vars and code vars stay in
step across the reload, and `vsync=`/`fps=` in `graphics.cfg` survived the next
launch.

The blank Max FPS value that preceded that is kept as a caution. The row
rendered empty although its def matched the working VSync row's shape exactly;
dumping the *live* `InterfaceObject`s - at creation and every 120 frames,
instead of re-reading pack data - showed the object perfectly healthy (kind 5,
role 9, visible, right position, colour and list index, the list gate firing)
but every string it picked was NULL. `SetObjectText` treats a NULL string as
empty text, `len 0`, without complaint: a row that lays out right yet shows
nothing is a resolved-string bug, not a def bug. The bug was one line in
`FpsNames()` - it formatted the names into static buffers but never pointed the
returned array at them.

Feature B - frame rates past 60 - needs no motion compensation after all.
The cap on the Max FPS row was the port being cautious: before the pacing was
measured it was not known how much of the game assumes one frame is a 60th of a
second. A survey of every delta-time consumer settled it: the car physics,
steering and stunts integrate through `g_fDeltaTimeSec` (CarA_HW.c), particles,
keyframe animation (`ExtractKeys.c`: every track advances `time += dt` in ms),
audio fades (AudioManager.c), the interface's timers and input repeat
(InterfaceManager.c) and the THP movie player (wall-clock: `thp.c` derives the
due frame from `SDL_GetTicksNS()`) all follow whatever delta the frame loop
gives them. `g_iDeltaTime60th` is fed but has no consumers. So `vi.c` just
paces at the chosen rate now, and the choices above 60 work: what the drawing
cannot fit in the shorter budget is dropped, not speeded - a 120 FPS choice on
a frame that costs 8.3-9.9 ms of work lands near 100, `graphics.cfg` still
remembers the choice. Measured: `--fps 120` gives 110 FPS while the work fits
8.33 ms and then drifts to ~98 with the game delta at ~8.8 ms; 30 and 60 are
unchanged. Watch list for anything a survey cannot see: gameplay feel at 144
and 240 (the integer-ms timers truncate harder as the delta nears their 1 ms
floor) and any logic that counts frames rather than time.

### Online play

Work in progress: Drag Race, Battle and Joyride play over a network, weapons and pickups
included. In Joyride, a world's key and gears count for every player. One host and its clients, each connected to the host only,
up to 8 players in Battle and Joyride, 4 in Drag Race (its worlds have the retail grid of 4;
the host can't start one with more, and the mode screen says why). One host to connect to,
because a Cloudflare tunnel only takes connections to the host. The retail game has 4 player
ports; online, players 5-8 start at spawns nobody has (so 4 or fewer always use the retail
spawns), a Battle world's AI spawns, or spots of our own found from the world's collision for
the largest car; scripts naming all 4 player spawns name theirs too, and the round summary
shows them in turns in its four rows. Players whose
enabled mods differ (ids and versions) don't play together: the client leaves saying so.

Multi-Player now opens Online or Local; Local is the game's own screen (on PC data the
port's, see above). Hosting opens a
lobby, and the host's choices in the game's own menus bring everyone to the car select
(`src/game/Port_Online.c`, screens in `Port_Menu.c`). Online, every car, world and weapon
is open and nothing reaches a save. In a level each machine simulates its own car, and
the others follow its inputs and are pulled towards where it says it is. The world holds
after loading and each round reset until the host says go, and the host decides who
finished first. Not in yet: AI opponents (Battle Options hides the row online; its Weapons row stays, and the host's choice travels with the level setup) and typing an
address with only a controller. `HWVX_ONLINE_ADDRESS` fills in
the Connect screen, for testing with `HWVX_AUTOINPUT`.

The transport's API is `src/port/net.h`, the place to start reading: reliable messages, and "latest" ones where a newer message replaces
one not yet sent. All of it travels over WebSocket, the one thing a quick tunnel is
known to carry for a client without `cloudflared` of its own. A socket thread does
the waiting outside the giant lock, so connections live through level loads.

Tunnel Host runs the player's own `cloudflared` (next to the game, or installed: it isn't
shipped, and can't run on Android or inside the Flatpak; those can still join) and shows a
join code, `name-of-the-tunnel/CODE`; the room code is there because a tunnel's address is
public. Clients reach it by `wss://`, with mbedTLS (a pinned release, `CMakeLists.txt`) and
the public roots in `src/port/net_roots.h` (refresh them by hand when one nears expiry; the
old generator `tools/gen_net_roots.py` was removed, git history keeps it) as well as any the system
has. Measured limits of a quick tunnel, which
the constants in `net.c` and `tunnel.c` follow: a connection silent for about 125 s is closed, and
a new tunnel's name can fail to resolve for over 80 s if looked up in its first few
seconds, so hosts should wait about 15 s before showing it and clients keep retrying.

Tests need no game data or window, and link only the transport:

```sh
cmake -S . -B build-tests -DHWVX_TESTS=ON && cmake --build build-tests --target nettest
build-tests/nettest selftest     # protocol code, no sockets
build-tests/nettest e2e          # a host and clients as separate processes
```

A whole session on one machine: `tools/online8_test.sh BUILD DATA OUT battle|drag|joyride`
runs one game as host (`HWVX_ONLINE_TEST`, see `Port_Online.c`) and 7 `netbot` clients
(`tools/netbot.c`), and fails on a crash, a desync of the cars or scores, or a missing round.

`HWVX_NET_SIM` makes any session's connection bad, for example
`HWVX_NET_SIM=lat=40,jitter=20,loss=1,stall=200,bw=64` (see `src/port/net_sim.c`). For two
machines, run `nettest host PORT ROOM PEERS SECONDS` and `nettest client ADDRESS ROOM
COUNT SECONDS` (see `tools/nettest.c`).

`tools/net_hostile.py` checked that a host (run under sanitizers) closes or refuses each protocol
violation and still serves a normal client afterwards, and `tools/net_tunnel_check.py` talked to a
host through a real tunnel; both were removed (git history keeps them). Test optimized builds as well: a masking loop once passed
at `-O0` and failed at `-O2`.

## Tools

The decomp tools are one Rust program, `hwvx-decomp` (`tools/decomp`; build it with
`cargo build --release --manifest-path tools/decomp/Cargo.toml`, it lands in
`tools/decomp/target/release/`; `hwvx-decomp` with no arguments lists the commands).
Run in this order on freshly imported sources (each is idempotent):

1. `hwvx-decomp import`: copy game files from the submodule, apply
   CodeWarrior → GCC syntax fixes. Won't overwrite existing files without
   `--force`.
2. `hwvx-decomp strip-sdk-decls src/game/*.c src/game/include/*.h`: drop the
   game's ad-hoc SDK/libc prototypes in favour of `sdk.h`.
3. `hwvx-decomp gen-protos --strip`: generate `game_protos.h` from function
   definitions and drop local re-declarations.
4. `hwvx-decomp slotify src/game/*.c`: rewrite raw pointer-slot accesses to
   `SLOT_LOAD`/`SLOT_STORE`.
5. `hwvx-decomp fix-casts BUILD_DIR`: wrap pointer↔integer conversions reported
   by GCC in `PTR`/`HND` (configure a build dir with
   `-DCMAKE_C_FLAGS=-fdiagnostics-add-output=sarif`, `ninja -k 0` it, repeat until 0 edits).
6. `hwvx-decomp fieldify src/game/*.c src/game/include/*.h`: pointer fields →
   `PTR32`, accesses → `GETP`/`SETP`; then repeat
   `ninja -C build -k 0 > build.log 2>&1; hwvx-decomp fieldify --revert build.log`
   until it reverts nothing (undoes same-named non-pointer fields).
7. `hwvx-decomp view-externs build.log`: where functions in one file declare
   the same global with different types (CodeWarrior allowed it, GCC
   doesn't), keep each function's type as a function-local view macro.
8. `hwvx-decomp gen-data`: C definitions for globals that exist only in
   the decomp's split data sections (needs the decomp built, for
   `build/HOTWHE/asm`). Pointer entries become handles at startup. With no
   arguments it regenerates `src/game/data_gen.c` for the names in
   `tools/gen_data_names.txt` (add a name when the link fails) with the port's
   `--raw`/`--hostptr`/`--bytes`/`--u16` choices; see `tools/decomp/src/gen_data.rs`
   for running it on other names.

Debugging aids:

- `cmake -DHWVX_SWAPCHECK=ON` (in its own build dir): every game read of pack
  data is checked against how it was swapped; mismatches are logged once per
  code address with the pack offset (`addr2line -e hwvx -f -i -p PC`).
- `HWVX_AUTOINPUT="700:start,+400:start,+150:a"` holds a button on
  controller 1 for 10 frames: `N:btn` at frame N, `+N:btn` once the game has
  gone N frames without reading the disc after the previous press (so
  loading times don't shift the script); `btn*N` holds for N frames
  instead of 10; a button ending in 2-4 is on that controller (`a2`), which
  then counts as plugged in;
- `HWVX_DUMP=dir` saves every 60th frame as a BMP; `HWVX_GXDEBUG=1` draws all
  geometry magenta with depth, blending and culling off.
- `HWVX_GPUDEBUG=1` creates the SDL_GPU device in debug mode (Vulkan
  validation layers, D3D12 debug layer) for the SDL_GPU renderers.
- Run with `stdbuf -oL` when piping the log, or it's lost on a crash.
- Every run keeps its log in the preferences folder (`src/port/runlog.c`): `hwvx.log` (each
  line with its time, a line a minute with the memory in use, the graphics card's too on
  Windows), `hwvx-previous.log` for the run before, and `hwvx-crashes.log`, an entry per run
  that ended badly: a crash (what, where as `hwvx.exe+0xOFFSET`, the stack; resolve with
  `addr2line -f -i -e hwvx.exe $((0x140000000 + 0xOFFSET))` against that version's unstripped
  build), a fatal error, or the graphics device taken away. `HWVX_NO_RUNLOG=1` turns it off.
  A lost device (the driver reset or hung: DXGI's 0x887A0005/6/7, Vulkan's
  `VK_ERROR_DEVICE_LOST`) ends the run with exit code 113 and a plain message instead of a
  crash; the game on its own starts itself again once. `HWVX_TEST_DEVICELOST=N` pretends
  one at the Nth frame shown (SDL_GPU renderers), `HWVX_TEST_CRASH=N` writes through a null
  pointer at frame N.
- `HWVX_CHEATS=1` turns on every cheat (save data is left alone).
- `HWVX_SAVES=json` saves to the JSON store (`<pref>/saves/default/`, see
  Saves above) instead of the emulated memory card. `HWVX_PREF_DIR=dir` puts
  the preferences folder elsewhere, so a test run never touches your saves.
  `savetest` (built with `-DHWVX_TESTS=ON`; `ctest -R savetest`, or
  `./savetest OUT --gci FILE` to round-trip a GameCube save) tests the store:
  round trips, atomic writes, damaged saves, backups, import.
- `tools/run_test.sh BUILD DATA OUTDIR NAME SECONDS [VAR=value ...]` runs
  the game once for a test: deterministic, a fresh `HWVX_PREF_DIR`, frames
  and log in OUTDIR, force-killed after SECONDS; `FAST=1` adds
  `HWVX_NO_VIWAIT=1 HWVX_NO_VSYNC=1`, so the fixed steps run faster than real
  time (the frames are the same). E.g. `FAST=1 tools/run_test.sh build
  orig/gc/files t cs 10 HWVX_START=carselect HWVX_MENUDUMP=1`.
- `test_content` (`-DHWVX_TESTS=ON`, `ctest -R test_content`, about a second)
  checks the content registry against the GameCube data (`orig/gc/files` by
  the sources, or `HWVX_TEST_GC_DATA`; skipped without): each scenario a
  fresh game in a child process with a stub renderer, opened with
  `HWVX_START`, checked from its `HWVX_MENUDUMP` log: the retail car select;
  extra cars and items named, pictured and numbered after their alias; each
  mode's world select against its progression script; the Adventure screen.
  `./test_content <scenario>` runs one, `HWVX_TEST_VERBOSE=1` shows the log.
- `HWVX_MENUDUMP=1` also logs, per screen created, the lists it shows by a
  variable as patched (the car, item and world selects' pictures, names and
  paragraphs, with the variable's range: `menudump: lists of interface 2 ...,
  variable 4: 0..34`, then `names 35 (obj 75): 0 "Twin Mill 2*" | ...`), and
  the progression scripts' levels: checks on what a menu offers are greps.
  E.g. `HWVX_START=menu:mode=challenge HWVX_MENUDUMP=1`: the challenge
  select's tracks (names 39..56).
- `HWVX_HUDLOG=1` logs, in gameplay, each interface created with no owner
  (no player's HUD) and how the widescreen HUD rule sees it
  (`hudlog: no-owner interface, header id 0 (...), 5 objects: 0:k8/r0@0 ...
  -> left`): left or right moves as a whole, centre and MIXED stay. Its
  static counterpart is `tools/hud_scan.py --data DIR`, every interface of
  every pack by side, through the viewer's `interfaces` command.
- `HWVX_START` boots straight into a menu, select screen or race, skipping
  the intro screens and the menus before it (`src/game/Port_Start.c`: it
  finds the screens through the menu pack's own go-to events and opens them
  as the menus do; a race starts as the title's demo loop starts one):
  `menu:mode=M` the screen M's One Player row opens (the Adventure screen,
  the challenge or Joyride world select, the drag race or battle options);
  `worldselect:mode=M` its world (track) select, past the options;
  `carselect[:mode=M][,car=N][,world=W]` (N and I below: a number, or a mod's car or
  item by its `uid://` id); `itemselect` (through the car
  select, which picks car N as an A press would, so the item select shows
  it; starting at item I);
  `race[:mode=M][,world=W][,car=N][,item=I][,players=P]`. M is `adventure` (or
  `mission`), `challenge`, `drag`, `battle` or `joyride` (default), and for
  `race` also `mpdrag` and `mpbattle` (the multi-player progressions); W a level
  of the mode's progression script by world name (`bat2_l9`, `ch1_l2`,
  `world1`) or index; N and I car and item numbers; P (1-4) local players on
  ports 1-P, all with car N and item I as the split car select leaves them
  (split-screen tests, with `mpbattle` or `mpdrag`). With
  `HWVX_DETERMINISTIC=1 HWVX_NO_VIWAIT=1 HWVX_NO_VSYNC=1` a select screen is
  up in a few seconds.
- `HWVX_PROTO=off|cars|added|replace`: the PS2 prototype's import mode (the
  launcher's Games page, `proto=` in sources.cfg): its three cars of its own
  added; all 36 of its cars added (the others as "... (prototype)"); or the
  release's 33 cars loaded from the prototype under their own numbers, its
  three added. `HWVX_PROTO_DIR=<folder>`: the prototype (default: sources.cfg's
  `ps2beta=`). `src/game/Port_Proto.c`; `tools/proto_race.sh` races with it.
  `HWVX_PROTO_DEBUGHUD=1` (`proto_debughud=1` in sources.cfg): a prototype
  car's HUD keeps the prototype's x/y/z position readout (blank by default).
  Its own three cars are finished with parts of the release's (nitrous trails,
  sounds and flames, cameras, stunt scores, lights, HUD, shadow:
  `src/game/Port_ProtoCars.c`, `docs-pending/beta-cars-finished.md`);
  `HWVX_PROTO_UNFINISHED=1` (`proto_unfinished=1`) leaves them as they were.
- `HWVX_IDS_LOCK=<file>`: the content registry's ids.lock (default: `ids.lock`
  in the preferences folder), JSONC: per kind (`cars`, `tracks`, `items`) a
  `uid://` id each with its `number`, `alias` (`base://HW_Cars/car_3`, the
  data it uses), `name`, `suffix`, `thumbnail` (a texture link), `unlocked`
  (in a new game), `active`. The game numbers entries that have no number
  (past every number given, `next`) and writes the file back; an entry keeps
  its number, `"active": false` keeps it reserved for content that's away
  (docs/xdl-format/README.md §10.5.1).
- `HWVX_LEVEL=<file>`: a level file (`tools/xdl_level.py compile`) applied to
  whatever level loads in the world it is made for (`src/game/Port_Level.c`);
  a mod's track brings one with `"level"` (docs-pending/mission-editor.md).
  `tools/level_test.sh BUILD DATA OUT` plays the sample level as a mod (world
  select, win, lose).
- `HWVX_WORLD=<folder>/world.jsonc`: a custom world (the superproject's
  `hwvx-x world demo|build`, docs/plans/custom-worlds.md) as a track over a
  base level (`"base"`, a track number): its own archive (`<folder>/<archive>.xgc`:
  one hub quadrant pack, one collision pack whose surfaces are the base's)
  composed over the base's world pack as it loads (`src/game/Port_World.c`);
  `HWVX_START=race:mode=joyride,world=<its id>` starts it (the base's mode:
  `battle`, `challenge`... for a base of those). None of the base shows,
  moves or plays: its placed objects, items, sky, movers (trains, spinning
  props), AI cars and routes, volumes, speakers, creatures, lights, weather,
  teleporter effects, and the script triggers and actions on any of them go
  (the log's `world: from the base level:` line counts them per kind); its
  rules, music, fog and surfaces stay. `HWVX_THINGLOG=N` (any level) logs the
  things alive by type every N frames.
  `tools/world_drive.sh BUILD DATA OUT NAME world.jsonc` drives it (GameCube
  data only for now). A world from a glTF: `hwvx-x world build PROJECT.jsonc
  OUT` (`tools/world-samples/ramp`: the generated demo as a glTF and its
  project file: scale, turn, materials to base textures and surfaces, start).
  `tools/world_pitch.sh BUILD DATA OUT NAME world.jsonc` measures how smoothly
  it drives: pitch spikes and terrain contacts per 100 units (`HWVX_CARLOG=3`).
- The editor's test drive (data browser, Level tab, F5): `HWVX_TESTDRIVE=1`
  raises the window, logs `testdrive: in the race` / `driving` and quits when
  the race is left for the menus; `HWVX_LEVEL_START=x,y,z,rotY` moves player
  1's start; `HWVX_START=race:...,world=uid://ID` starts a registered track.
- `HWVX_TEST_EXTRA_CARS=N` adds N cars past the data's (33 on every
  release), each loading a base car's pack (3, 4, ...) under its own number
  and id (`uid://hwvx-test-extra-car-K`); `HWVX_TEST_EXTRA_ITEMS=N` the same
  for items (packs 0, 1, ...). The car and item selects show them as the
  entry they alias with " (test)" after its name, and its picture, or the
  texture `HWVX_TEST_EXTRA_CAR_THUMB` / `HWVX_TEST_EXTRA_ITEM_THUMB` names
  (a link to a loaded pack's texture, `base://HW_IPack/interface_6/texture/70`).
  They start locked;
  `HWVX_TEST_UNLOCK_CARS=33,34` / `HWVX_TEST_UNLOCK_ITEMS=12` unlock them
  through the game's code variable as the first car / item select opens
  (autosaved). For testing the content registry (`src/game/Port_Content.c`:
  the car, track and item counts and unlocks, sized from the data; entries
  past the save struct's arrays persist only in the JSON save). Item
  numbers aren't `HW_Items` pack ids (its packs 16-79 are the AI's): an
  extra item loads the pack the registry maps it to
  (`Port_ContentItemPack`), so `HWVX_TEST_EXTRA_ITEMS=6` items 16 and 17 load
  packs 4 and 5.
- `HWVX_ORIGINAL_MAINMENU=1` keeps the main menu as the release has it (no
  port rows), `=0` the port's; overrides `mainmenu=` in `graphics.cfg`.
- `graphics.cfg` `movies=off` skips the movies, like the PC release's Disable
  Movies option (`HWVX_NO_MOVIE=1` or `0` overrides).
- `HWVX_FFMPEG_DIR=dir` loads FFmpeg for the PC and PS2 movies from `dir` only
  (`libavformat.so.63`, `libavformat.63.dylib`, `avformat-63.dll` down to FFmpeg 6's 60);
  a folder without it shows the skip (`ffmpeg: no FFmpeg 6-9 found ...`).
- `HWVX_HANDLING=2` (or `0`) drives with the PC's third handling mode (or the
  cars' own) whatever Options says; `HWVX_CARLOG=1` logs the player's car
  every 30 frames (handling, gear, rpm, wheel speed, speed, steering, turbo,
  flags, position), `=2` the AI's cars too, `=3` also the player's pitch and
  the terrain contacts (crease edges, box corners) every frame, `=4` each box
  corner contact with the plane it met. `tools/drive_test.sh BUILD DATA
  OUT NAME SECONDS [VAR=value ...]` runs a scripted drive (a race, the gas
  held, a turn) and prints that log: run it with and without
  `HWVX_HANDLING=2` to compare.
- `HWVX_SPLITSCREEN_LOD=gc` draws models one level coarser in split screen as
  the GameCube did (default: full detail, like the PC release; `graphics.cfg`
  `splitlod=full|gc`).
- `HWVX_RESSCALE=0.5..2` (or `--res-scale N`; any value in that range, not
  saved) renders at that times the window's size (`graphics.cfg
  resscale=0.5|0.75|1|1.5|2`, the launcher's Settings > Display; default 1):
  below 1x for weak GPUs, above 1x box-filtered down as supersampling.
  `HWVX_RESFILTER=nearest` (`resfilter=nearest`, no launcher row) shows a
  scale under 1x with square pixels. The render size is capped at the
  renderer's largest target (OpenGL: its texture/renderbuffer/viewport
  limits; SDL_GPU 16384), keeping the shape, logged once per window size.
  HWVX_DUMP frames and screenshots are at the render size; the data
  browser's embedded view is never scaled (it asks for the pixel size it
  shows).
- `HWVX_DETERMINISTIC=1` makes runs repeatable, to compare builds frame by
  frame: a fixed random seed (`HWVX_SEED=n`, default 1), a fixed frame step
  (`HWVX_FIXEDSTEP=us`, default 16667) instead of measured time, and world
  loads in one go. Background quadrant loads and sound still follow timing.
- `HWVX_GEOMLOG=1` logs, per pack, how the GameCube's or PS2's geometry was
  converted to the indexed layout (`src/game/Port_Geometry.c`).
- `HWVX_PS2CULL=1` (PS2 data) turns the PS2's strips to the GameCube's winding
  and culls back faces like the other releases, instead of drawing both faces;
  experimental: some faces end up the wrong way round and go missing.
- `HWVX_XDL_WRITE=1` writes every data pack and world quadrant as loaded and
  converted to a cache, one file per pack file:
  `<pref>/xdl/<gc|pc|ps2>/<file>.xdl` (`HWVX_XDL_DIR=dir` puts it elsewhere).
  `HWVX_XDL=1` loads packs from that cache where it has them, skipping every
  conversion (byte-swapping, geometry, PS2 textures and sound); a file whose
  source changed (size or modification time) is ignored. Step 1 of
  `docs/xdl-format` (HWVX-X-FILE-EDITOR); see `src/port/xdl.c`. Data folders
  only, not disc images.
- `HWVX_LOADTIME=1` logs how long each data pack and quadrant takes to load.
- `HWVX_HEAPLOG=1` logs the game heap's peak use (`heap 0: peak X of Y MB`, each MB) and the
  ARAM heap's (`aram: peak X of 15.98 MB, N of 1024 blocks`). `HWVX_ARENA_MB=N` (8-1024,
  default 128) sizes the game heap; running out stops with a clear error. Asset limits:
  docs-pending/asset-limits.md.
- `HWVX_TEX_BUDGET=MB` (default 512): GPU texture memory kept before the least recently used go.
- `hwvx-audiodec IN OUT.wav|- [--mono] [--rate HZ]` (built with the game) decodes WAV, FLAC,
  Ogg Vorbis and MP3 for tools/xdl_media.py and tools/xdl_mod.py (`HWVX_AUDIODEC` names it);
  a mod's `"sounds"` are decoded by the game itself. `tools/mod_sound_test.sh` hears one in a race.
- `HWVX_LAUNCHER_SHOT=file.bmp` saves the launcher's first frame and closes it
  (testing). `HWVX_LAUNCHER_TAB=play|games|saves|convert|mods|settings|credits` opens
  that page (`settings/display|audio|controls|game`: and that section); `HWVX_LAUNCHER_INPUT="rb,ddown,a"` presses keys (`pgup pgdn tab up
  down left right enter esc`), gamepad buttons (`lb rb a b start dup ddown dleft
  dright`), clicks (`click:X:Y` in the 640x420 view) and the wheel (`wheel:N`,
  notches, up positive) first, and the shot is
  taken after them; `HWVX_LAUNCHER_DISC=pc=IMAGE` (or `ps2=`) imports a disc
  image as if picked; `HWVX_LAUNCHER_IMPORT="FILE;FILE"` opens the saves
  preview. With `HWVX_PREF_DIR` none of it touches your own files.
- HWVX Editor (`tools/browser`, 0.3.9): drop files anywhere on its window and they go into the
  game. A picture becomes a skin (an edited copy of a car's paint is told by what it looks like,
  whatever its name and size), a skin's menu picture (3 wide by 2 high, or `icon.png`), or a
  texture of a pack (by its place in the export: `HW_Cars/car_9/1.png`, or a whole folder laid
  out so); recordings named `idle 900.wav`, `on 3000.wav`, `off 3000.wav` a car's engine; a song
  one of the game's; a model (`.glb`) a car, or a rim when it is a wheel alone; `.jsonc` levels,
  `collectibles.jsonc`, `shop.jsonc` and `.xmod` mods are put in place;
  level and mod projects, disc images and movies open. What is clear goes in at once, the rest is
  asked about; each drop has an Undo, and what was replaced is kept two weeks (`replaced/` in the
  editor's folder). Files go into the player's own save folder ("My game") or an `extras/` folder
  that ships with a build ("A build to share"). `tools/browser/src/install.rs` has the rules.
  - My game lists what was added (skins, packs, levels, sounds, mods): try on, rename, turn on or
    off, take out. Cars shows each car in its skins; Pick colors makes a color skin with the car
    changing as you pick, Paint it opens a copy of the paint in your paint program and shows each
    save on the car, and Menu picture from this view makes the skin's picture for the car select.
  - Worlds, Level editor, Mods, Music & movies and Game files are what the editor had before; the
    raw data's tree is on Game files, or everywhere with View > Technical details. The level
    editor's Put in my game installs the level as a mod. F1 lists the shortcuts.
  - The level editor's + Add > Rule... adds ready-made gameplay in one step (a finish line,
    checkpoints, a time limit, clock and penalty pickups, things to collect or carry home, laps,
    a race against rivals, a locked gate, a zone to hold and more: 23 rules, each tried in the game), and + Add > Pickup,
    here lists the game's 48 pickups by name. `tools/browser/RULES.md` has the rules, what the
    original levels use, and what the game does with each part. Collect them all and Laps count
    on the HUD, in the place Joyride counts its gears. `HWVX_SCRIPT_LOG=1` logs each trigger of a
    level as it fires and the places each screen has for a level's numbers; `HWVX_DUMP_EVERY=N`
    saves every Nth frame of `HWVX_DUMP`.
  - + Add > Scenery... (0.3.5) shows every kind of object the level's world has, by picture
    (drawn by the game: the viewer's `screenshot` with `objects`), and puts copies of them
    anywhere: placed, turned, tilted. They break, block or are only looked at as the ones they
    copy, and triggers can name them (`destructible_killed`, `destructible_change_mode`). In
    level.jsonc: `props`, `{"pos", "rotY" (radians), "tiltX", "tiltZ" (degrees), "quad",
    "template": a base world's instance, "respawn"}`. An object the world has already can be
    taken out of a level or copied (the base world's Scenery list, or a click in the view).
    What is part of the world's ground mesh is neither.
  - Time of day and weather (0.3.6; the level's second page, or + Add): pictures to click, seen in
    the 3D view at once: dawn, day, sunset, dusk or night, six moods for the Underworld, and
    rain, snow, a blizzard, a sandstorm or smog, with sliders for brightness, haze, the sun's
    place, how much falls and where the wind comes from. A sky of your own is a PNG or JPEG all
    the way round. + Add > Light, here puts a light in the level: a colour, a reach, a strength,
    with or without a glow; it lights the world and the cars, at any hour. The page's pictures
    are drawn by `tools/skies/make_cards.py`.
  - Walls, routes and rivals (0.3.7): + Add > Wall or route, here puts a wall of light across the
    road, or an arena's edge all round; a route is clicked along the road, point by point, or is
    the way of the last test drive. + Add > Rival, here is a car that races, fights, hunts you,
    guards a place or drives about, on the game's own roads and the level's routes. The level's settings
    have its medal times, or take them from the last test drive. "Look at it", or F, brings the
    camera to what is selected.
  - Cutscenes (0.3.7; + Add > Cutscene, `src/cutscene_ui.rs`): the 3D view becomes the game's screen,
    and what it shows is the shot: fly there, press Take what I see now, and Then move to what I
    see now for the camera to go from one to the other. A shot can go round a car or a place, or
    ride on a car. Play it plays the whole scene in the 3D view as the game will. It begins with
    the level, as a counter gets to a number, or in a zone the ready-made rule makes for it.
  - A car model of your own (0.3.8): a `.glb` dropped on the window is a new car that drives like
    the one picked for it: a mod in My game with the model, and with a menu picture drawn from it
    (`src/carpic.rs`). What to name its objects and materials is under Car models of your own, in
    the mods' part of this file.
  - If the game behind the 3D view stops, it is started again with what was open. An unsaved
    level is copied every 15 s and offered back after a crash. A graphics driver that refuses the
    window's drawing, or gives up on it, no longer closes the editor: it starts again with OpenGL
    (View > Window drawing). `editor-crash.log` and `viewer.log` are in Help > The editor's folder.
  - 0.3.4 is a stability release. The 3D view lost a command buffer, with its descriptor heaps
    and uniform buffers, for every frame it showed (a readback's fence released before SDL had
    seen it signalled: `GPU_GrabFetch` in `src/port/gx_sdlgpu.c` has the story), until the
    graphics driver gave up; it no longer does. The 3D view draws nothing while a test drive runs
    or the editor is minimized (the viewer's `hold` command). When the game behind the 3D view
    or a test drive ends by itself the editor says why: Windows reset the graphics driver (the
    game's exit code 113), or it crashed and where. `viewer-stops.log` in the editor's folder
    keeps a line per stop.
  - It needs `hwvx`, `hwvx-x` (levels and mods; built from the HWVX-X-FILE-EDITOR repository) and
    `schemas/` beside it. The level editor's guide is `docs/level-editor.md` there.
- `HWVX_VIEWER=port` runs the game as the data browser's preview and editing
  server instead of the game (`src/port/viewer.c`; 0: any free port, logged):
  line-delimited JSON on 127.0.0.1 to list and load packs, read their nodes,
  get and set fields, frame them and save frames (`docs/viewer-protocol.md`).
  `HWVX_VIEWER_SCHEMAS=dir` names the schemas folder. Its window is hidden:
  the browser shows the picture in its own window, through shared memory
  (`frames`); `HWVX_VIEWER_WINDOW=1` shows the game's window as before
  (debugging; the browser's `--viewer-window`), `HWVX_VIEWER_STATS=1` logs the
  readback's cost each second. Packs load with their sounds (the browser's
  textures, sounds and songs, decoded and played by the game);
  `HWVX_VIEWER_AUDIO=0` loads them without. `world` loads a whole level as
  the game does, its quadrants streaming around the camera (orbit or free
  fly), with overlays (regions, loaded quadrants, collision, volumes, spawns,
  nav paths; `src/port/viewer_world.c`). `skin` puts a skin on the car on show (`skin`: its name,
  null: none; `skins` and `texturepacks`: the folders to read; `texturepack`: the pack to draw)
  and lists the car's. The browser is
  `tools/browser` (`cargo run --release --manifest-path tools/browser/Cargo.toml
  -- --data DIR`), and `tools/viewer_client.py` sends requests from the shell.
- `HWVX_AUDIODUMP=file` writes the mixed audio to `file`, raw float32 stereo
  at 48000 Hz (e.g. `ffplay -f f32le -ar 48000 -ac 2 file`).
  A level's song starts only after the intro objectives box's Continue (every level song opens with a
  silent hold loop until the level script jumps it to its main section), so a run with no input has
  no music in its dump: press A first (e.g. `HWVX_AUTOINPUT="+240:a,+60:a"`).
  `xdlrs audio level DUMP.f32 [--window S] [--from S]` prints a dump's loudness per window and band.
- `HWVX_FPSLOG=1` logs the frame rate and the game's average frame delta every 5 s.
- `HWVX_GPUTIME=1` logs every 120 frames the EFB and window size, the render passes,
  clears, EFB copies (and their size), display copies and readbacks per frame, and the
  GPU time per frame: on OpenGL split by `GL_TIME_ELAPSED` queries into the scene,
  shadow volumes, the shadow mask's EFB copy, the draw applying it, the rest and the
  display copy (Apple's GL books the copy under the draw after it); on SDL_GPU the
  CPU's wait on the frame's fence (it adds a stall). `tools/gputime.sh` runs one
  unpaced timed run at a window size (`HWVX_START=race:mode=challenge
  HWVX_AUTOPILOT=1` for a race; the attract demo is split screen, so no shadows).
  What grows with the window is the shadow mask, not the scene (OpenGL, a race,
  M2 Max: the scene 0.7 ms at 1280x960, 1.0 at 3600x2160). The game counts its
  shadow volumes in the EFB alpha, copies the EFB (the game's only `GXCopyTex`)
  and darkens where the copy's alpha isn't 0 with one full-screen quad. The port
  counts the volumes in the stencil as well, copies nothing and draws the quad
  where the stencil isn't 0 (no full-EFB copy, and on SDL_GPU no render pass
  split for it; identical up to 63 overlapping volumes). The cost was the
  quad: its alpha compare only exists in the general shader (`gx.frag`), which
  over the whole EFB cost more than the copy, so with the stencil the compare is
  rewritten as an ADD giving the same value and the quad gets a specialised
  shader (on SDL_GPU precompiled as `gx_tev9`, its setup in `tools/tevkeys.txt`); OpenGL at 3600x2160
  went from 4.4 to 2.0 ms of GPU. `HWVX_SHADOW_COPY=1` keeps the EFB copy (to
  compare; also used by a renderer without stencil, logged as `shadow mask:`);
  OpenGL's copy keeps its texture storage instead of reallocating it each frame.
- `HWVX_REFLECT_STATS=1` logs, every 120 frames with live reflections on, their pictures'
  size and what preparing them took (the CPU's part).
- `HWVX_FPSHUD=1` (or Show FPS in the Graphics menu's Advanced screen; `=0` keeps it
  off) draws an on-screen overlay, top left: current FPS, the average since boot, and the 1% low; frame gaps over 250 ms (movies, loads) don't count.
- `--show-position` (or `HWVX_POSHUD=1`) draws under it, per human player, the car's
  position (x y z), heading in degrees (forward is sin h, 0, cos h: the `start` of a
  custom world's `world.jsonc`, `HWVX_LEVEL_START`), speed and the collision grid
  square it is in (`CELL x y z`), in any level. F9 writes the same to the log as one
  line per player (`pos: player 1 x ... heading ... cell ...`) to mark a spot while
  driving. `HWVX_DUMP_HUD=1` puts the readouts in `HWVX_DUMP` frames too (they are
  left out by default).
- `HWVX_THREADTRACE=1` logs every background world/car load: how long it held
  the giant lock, and how long the frame that started it waited for it. A load
  that never runs, or a wait of many milliseconds, means the loader thread is
  being starved; see `Port_GiantLock` in `src/port/os.c`.
- `HWVX_NO_DIALOG=1` skips the error dialog on a fatal error (scripted runs).
- `HWVX_NO_TEVGEN=1` draws everything with the general pixel shader
  (`gx.frag`) instead of the ones specialised to each TEV setup
  (`src/port/gx_tevgen.h`), to compare. `HWVX_STATS=1` logs how many draws
  used which.
- `HWVX_NO_MESHCACHE=1` builds pack geometry's vertices on every draw, as
  before the mesh cache (`src/port/gx_mesh.c`), which otherwise builds each
  level's vertex and index buffers the first time it is drawn and keeps them on
  the GPU until its pack is released. `HWVX_MESHVERIFY=1` checks every draw
  against a fresh build and logs what differs (geometry rewritten in place).
  `HWVX_MESHSHARED=1` stores each vertex once and draws with indices (less
  memory, but a few edge pixels differ on Apple GPUs; the default stores the
  triangles' vertices in order and matches the per-draw build exactly).
  `HWVX_STATS=1` logs the cache's draws and memory, the vertex bytes uploaded
  per frame and the CPU time spent drawing pack geometry.
- Textures (`src/port/gx_tex.c`): block-compressed ones go to the GPU as they
  are stored, where it samples BC1/BC3 and draws them the same: the PC
  release's DXT1/DXT5 when it is drawn with its own colours (`pctextures=pc`;
  with the GameCube's, the default, each texel is squared, so they are
  decoded), and GameCube CMPR re-tiled to BC1 only where every colour comes out
  as the GameCube draws it (few do: its middle colours are 5/8 of the way,
  BC1's 21/32, and its transparent texels keep a colour that the GO sign's glow
  shows). The rest decode to RGBA8 on the CPU at first draw, as the hardware
  would. `HWVX_TEX_CMPR=close` also takes CMPR textures whose transparent
  texels are safe (middle colours up to 12 levels off; a third of the memory).
  `HWVX_TEX_DECODE=1` decodes everything. Textures with the same content share
  one GPU texture (`HWVX_TEX_SHARE=0`: one per texture object). `HWVX_STATS=1`
  logs the textures resident, their memory against RGBA8 and the time first
  draws spend making them.
- `HWVX_TEVKEYS=tools/tevkeys.txt` appends each TEV setup the game uses that
  the file doesn't have yet. SDL_GPU only has specialised shaders for the
  setups listed there (rerun `xdlrs shaders gen`); OpenGL builds its own.
  `tools/tevcheck.sh tools/tevkeys.txt --random 2000 --exact` checks the
  specialised shaders against `gx.frag` (needs a display).

`xdlrs shaders gen` (`tools/xdlrs`, run in the checkout) regenerates
`src/port/gx_shaders.h` after a change in `src/port/shaders/` or
`tools/tevkeys.txt`: GLSL for OpenGL, and glslang → SPIR-V (Vulkan),
SPIRV-Cross → MSL (Metal) and HLSL → DXC → DXIL (Direct3D 12). The header is
committed, so building the game needs none of these tools. It looks for them
in `~/.local/opt/shadertools/{bin,dxc/bin}` (`--tools DIR`), then on `PATH`;
glslang and SPIRV-Cross build from the Khronos sources with CMake (Homebrew's
`glslang`, `spirv-cross` and `directx-shader-compiler` work too), and DXC
has prebuilt Linux releases (keep its `lib/` next to `bin/`: `libdxil.so`
signs the DXIL, which Direct3D 12 requires). A shader whose SPIR-V comes out
as the header has it keeps its committed SPIR-V, MSL and DXIL, so a rerun on
another machine (another dxc build gives other DXIL) only changes the shaders
whose source changed; `--fresh` rewrites them all.

`tools/xgc_inspect.py` (a data pack's TOC, header, root objects and which words are
pointers, for writing swap walkers in `src/game/Port_Swap.c`) was removed; git history
keeps it.

`hwvx-decomp asm-args NAME...` reports which argument registers a function reads
in the original, and which it passes straight on to a call; use it to settle
call sites that disagree with a definition.

`hwvx-decomp gen-protos` also declares functions whose signatures use a type local to
their own file, with those pointers as `void *`; the declaration is hidden from
that file and from files that declare the function with their own copy of the
type (CMake defines `HWVX_SRC_<file>` for each game source).

### Updating from the decomp

`hwvx-decomp import --merge` three-way merges the decomp's changes since
`src/game/DECOMP_REVISION` into the patched files (base: old decomp file,
ours: `src/game`, theirs: new decomp file). New code arrives unrewritten;
resolve any conflicts, then rerun steps 2–7 (all idempotent). Run `hwvx-decomp fieldify`
with `--only <merged files>` so files the merge didn't touch keep their hand
fixes (the import prints the command).

## Status

Work in progress: it plays the intro movies, boots to the title screen, the
menus work with gamepad or keyboard, and races (including the attract-mode
demo) run with graphics, sound and music.

- [x] Build system, platform layer: window/GL context, VI frame pacing,
      threads, heap arena + handles, DVD → data dir, CARD → save files,
      PAD → SDL gamepad/keyboard, AX mixer → SDL audio stream, MTX/VEC
- [x] Pointer slots, pointer↔integer conversions and struct pointer fields
      converted to 32-bit handles (tool-driven, ~9k sites)
- [x] Game sources compile and link on 64-bit (x86-64 Linux, GCC)
- [x] Decomp code merged in up to the latest decomp commit (see
      `src/game/DECOMP_REVISION`)
- [x] Globals from the original data sections (`src/game/data_gen.c`)
- [ ] Byte-swapping of asset formats on load (`src/game/Port_Swap.c`): pack
      container and tables, textures, SFX, shaders, the MCP, interfaces,
      worlds (cars, quads, items, lights) and cars are done; triggers/actions,
      animation key data and geometry are next
- [x] GX renderer: FIFO/display-list vertex decoding, all texture
      formats, matrices, texgen, lighting channels, TEV, blending, fog
      (no render-to-texture or indirect texturing yet), on OpenGL
- [x] SDL_GPU renderers: Vulkan (Linux, and MoltenVK on macOS) and Metal
      tested; Direct3D 12 tested under CrossOver only, not on Windows hardware
- [x] Music
- [x] THP movies; the PC's Bink and the PS2's PSS movies through the player's FFmpeg (`src/port/bink.c`, `pss.c`)
- [ ] Aux-bus reverb, ADPCM
- [ ] Logitech wheels / force feedback via SDL haptics (no wheel reported yet)
- [ ] IPL ROM font for the debug text printer (empty font for now)

### Missing game code

The decomp now has C for every game function; a few are still m2c-quality
drafts that need checking against the assembly when they misbehave.
