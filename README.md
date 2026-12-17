![image](https://github.com/mytechnotalent/kDOOM/blob/main/kDOOM.png?raw=true)

## FREE Reverse Engineering Self-Study Course [HERE](https://github.com/mytechnotalent/Reverse-Engineering-Tutorial)

<br>

# kDOOM

A minimal Doom-format WAD engine.

<br>

# Build

```sh
make            # build kdoom.exe (Windows, MinGW) or kdoom (Linux/macOS, system raylib)
make run        # build and play E1M1 of wad/doom1.wad
make run IWAD=wad/doom2.wad MAP=1     # pick another IWAD and map
make clean      # delete the executable
```

On Windows the Makefile links the raylib 5.5 MinGW release in `vendor/`
(`RAYLIB=...` points it elsewhere). On other platforms install raylib and run `make`.

<br>

# WADs

`wad/doom1.wad` is the official shareware IWAD (v1.9, freely redistributable).
For Ultimate Doom, copy your own purchased `DOOM.WAD` (Steam/GOG) to `wad/doom.wad`.
For Doom II, copy `DOOM2.WAD` to `wad/doom2.wad`. kDOOM picks the first one it finds
in this order: doom.wad, doom2.wad, doom1.wad. The shareware IWAD refuses PWADs in
vanilla Doom, but kDOOM does not, so you can test your maps against it as well.

<br>

# Configuration

`kdoom.cfg` holds the startup settings. kDOOM reads it from the folder it is run
from, or else from the folder `kdoom.exe` is in. Each setting
is a `key = value` line and `#` starts a comment. If the file or a setting is missing,
the default below is used.

```ini
# Window size in pixels (resizable; 4:3 game frame, letterboxed if wider)
width = 1280
height = 960
# Start borderless fullscreen at the native desktop resolution
fullscreen = 0
# Render scale relative to the displayed 4:3 view (2.0 = 2x supersampling)
vid_scalefactor = 1.0
# Explicit render resolution W H (overrides vid_scalefactor; 0 0 = automatic)
vid_setsize = 0 0
# Texture filter: 0 none, 1 linear, 2 trilinear, 3 anisotropic
vid_filter = 3
# Maximum anisotropic samples (1-16)
vid_aniso = 16
# Sector light mode (GZDoom gl_lightmode values; 8 = Software, 3 = Dark)
gl_lightmode = 8
# Dynamic lights from projectiles, explosions and muzzle flashes
vid_dlights = 1
# Procedural brightmaps on lights, liquids, lava and fire
vid_brightmaps = 1
# GPU post-processing: bloom strength, ambient occlusion, FXAA
vid_bloom = 0.22
vid_ao = 0.40
vid_fxaa = 1

# Skill level: 1 easiest (half damage, double ammo), 2 easy,
# 3 medium, 4 hard, 5 nightmare
skill = 1
```

| Setting | Default | Meaning |
| --- | --- | --- |
| `width` | 1280 | Window width in pixels (resizable) |
| `height` | 960 | Window height in pixels (resizable) |
| `fullscreen` | 0 | Start in borderless fullscreen at native desktop resolution |
| `vid_scalefactor` | 1.0 | Internal render resolution multiplier relative to the displayed 4:3 area in display pixels (including HiDPI); values above 1.0 supersample |
| `vid_setsize` | 0 0 | Explicit internal render resolution `W H`; `0 0` derives it from the window and `vid_scalefactor` |
| `vid_filter` | 3 | Texture filter mode: `0` none (nearest neighbor), `1` linear (bilinear), `2` trilinear (bilinear with mipmaps), `3` anisotropic (trilinear + up to `vid_aniso` samples) |
| `vid_aniso` | 16 | Maximum anisotropic filter samples (1-16) |
| `gl_lightmode` | 8 | Sector light mode using GZDoom's values: `0` Standard, `1` Bright, `2` Doom, `3` Dark, `4` Doom Legacy, `5` Build, `8` Software, `16` Vanilla |
| `vid_dlights` | 1 | Dynamic lights from fireballs, rockets, plasma, BFG shots, explosions and the player's muzzle flash |
| `vid_brightmaps` | 1 | Procedural fullbright pixels on emissive textures/flats (`LITE*`, `LIGHT*`, `FIRE*`, `LAVA*`, `NUKAGE*`, `SLIME*`, waterfall flats and similar) |
| `vid_bloom` | 0.22 | GPU bloom strength (`0` disables) |
| `vid_ao` | 0.40 | GPU ambient occlusion strength from the renderer's depth channel (`0` disables) |
| `vid_fxaa` | 1 | GPU FXAA (`1` on, `0` off) |
| `skill` | 1 | Skill level 1-5 (see below); `-skill` on the command line overrides it |

The game renders its 3D view and HUD at an internal resolution decoupled from the
window: by default it matches the native display pixels of the 4:3 view (including
HiDPI), and `vid_scalefactor` renders above it for supersampled anti-aliasing (for
example `2.0` on a 4K display, or `vid_setsize = 7680 4320` for an 8K-class buffer).
The renderer writes a truecolor RGBA framebuffer: palette indices are resolved to
RGB through the active palette and colormap before filtering, so bilinear,
trilinear mipmaps and anisotropic sampling blend real RGB instead of quantizing back
to 256 palette colors. World columns are rasterized in parallel across CPU cores,
uploaded directly to the GPU, and presented with a GLSL post-processing pass (bloom,
depth-based ambient occlusion and FXAA) scaled to fit any resizable window up to the
16384x16384 render-target limit. The 4:3 game frame is preserved on wider displays.
F11 toggles borderless fullscreen at the native desktop resolution.

| Skill | Things placed | Extra |
| --- | --- | --- |
| 1 | Easy | Damage taken is halved and ammo pickups give double |
| 2 | Easy | |
| 3 | Medium | |
| 4 | Hard | |
| 5 | Hard | |

<br>

# Run

```sh
kdoom                                   # first map of the IWAD
kdoom -warp 1 3                         # E1M3
kdoom -warp 07                          # MAP07 (Doom II)
kdoom -warp MAP07                       # by name
kdoom -iwad wad/doom.wad -file mymap.wad -warp 1 1 -skill 4
kdoom -file mymap.wad -nomonsters       # walk your map without monsters
```

| Option | Meaning |
| --- | --- |
| `-iwad <file>` | IWAD to use (otherwise the first one found, see above) |
| `-file <files...>` | PWADs to load on top, later ones win |
| `-warp <e> <m>`, `-warp <mm>`, `-warp <name>` | Start map |
| `-skill <1-5>` | Skill level, overriding `skill` in `kdoom.cfg` (default 1, the easiest) |
| `-nomonsters` | Leave monsters out |
| `-vid_scalefactor <x>` | Override internal render scale (e.g. `2` for 2x supersampling) |
| `-vid_setsize <w> <h>` | Set an explicit internal render resolution (e.g. `7680 4320`) |
| `-fullscreen` | Start in borderless fullscreen at the native desktop resolution |
| `-vid_filter <0-3>` | Override texture filter mode (none, linear, trilinear, anisotropic) |
| `-vid_aniso <1-16>` | Override maximum anisotropic samples |
| `-gl_lightmode <mode>` | Override sector light mode (for example `3` Dark, `8` Software, `16` Vanilla) |
| `-vid_dlights <0/1>`, `-vid_brightmaps <0/1>` | Toggle dynamic lights or procedural brightmaps |
| `-vid_bloom <x>`, `-vid_ao <x>`, `-vid_fxaa <0/1>` | Override GPU post-processing |

| Input | Action |
| --- | --- |
| W / S | Move forward / back |
| A / D | Strafe left / right |
| Mouse, ← / → | Turn |
| Space | Jump |
| ↑, left mouse | Shoot |
| ↓ | Next weapon (fist, chainsaw, pistol, shotgun, super shotgun, chaingun, rocket launcher, plasma gun, BFG; skips weapons with no ammo) |
| E | Use (doors, switches); after dying, restart the map |
| 1-7 | Weapon slot (press 1 or 3 again to swap fist/chainsaw, shotgun/super shotgun) |
| Tab | Automap on/off |
| - / = | Zoom the automap out / in |
| Shift | Walk (running is the default) |
| F11 | Toggle borderless fullscreen at native desktop resolution |
| Esc | Quit |

<br>

# What is implemented

- **WADs:** IWAD plus any number of PWADs; PWAD lumps override IWAD lumps by name
  (maps, textures, flats, patches, sprites, sounds). Doom-format maps (ExMy and MAPxx).
- **Texture packs (Boom-style resources)** such as OTEX: each WAD's `TEXTURE1`/
  `TEXTURE2` is read with its own `PNAMES`, so packs never break the IWAD's textures.
  Textures that use a missing patch are skipped. There is no limit on lumps or texture
  counts, and textures up to any size (OTEX's 1024 x 512) are allowed. Textures are
  built on first use. Boom `ANIMATED` and `SWITCHES` lumps are read, along with
  vanilla Doom's built-in animations and `SW1`/`SW2` switches.
- **Renderer:** resolution-independent multithreaded software BSP renderer (dynamic
  internal resolution, no fixed 320x200 buffer) writing truecolor RGBA, uploaded to
  the GPU and scaled to a resizable, high-DPI window with optional supersampling via
  `vid_scalefactor` or explicit `vid_setsize`, preserving Doom's 4:3 framing.
  Supports perspective-correct walls, floors and ceilings, sky, Doom's diminishing
  light and fake contrast, masked mid-textures, rotated and full-bright sprites, fuzz
  (spectres, invisible weapon), animated flats and textures, and scrolling walls.
- **Graphics quality options:** texture filter modes None/Linear/Trilinear/
  Anisotropic (mipmaps generated per texture/flat, up to 16 anisotropic samples),
  sector light modes Standard/Bright/Doom/Dark/Doom Legacy/Build/Software/Vanilla
  (`gl_lightmode`), dynamic lights from projectiles and muzzle flashes, procedural
  brightmaps for emissive textures and flats, and GPU post-processing with bloom,
  depth-based ambient occlusion and FXAA (`vid_bloom`, `vid_ao`, `vid_fxaa`).
- **Automap** (Tab) showing walls you have seen, plus all walls with the computer map.
- **Game loop:** fixed 35 Hz ticks with interpolated rendering.
- **Player:** momentum, friction, wall sliding, steps, gravity, jumping, weapon bob.
- **Weapons:** all nine, with ammo, muzzle flashes, autoaim, and berserk fists.
- **Monsters:** every Doom and Doom II monster. They look, wake, chase, attack in
  melee, with hitscans and with missiles, feel pain, die, gib, drop items, fight back
  against monsters that hurt them, open plain doors, and trigger the walk-over lines
  monsters may use (including monster-only teleporters). Boss deaths trigger the
  E1M8, E2M8, E3M8, E4M6, E4M8 and MAP07 specials.
- **Projectiles**, splash damage, and exploding barrels.
- **Pickups:** health, armor, ammo, backpack, weapons, keys, megasphere, soulsphere.
- **Power-ups**, all working:

  | Power-up | Effect |
  | --- | --- |
  | Invulnerability | No damage for 30 s; inverted gray view; glowing-eyes face |
  | Berserk | Full health, fists hit 10x harder, switches to fists, fading red tint |
  | Partial invisibility | 60 s; monsters aim wildly; your weapon is drawn as fuzz |
  | Radiation suit | 60 s; no damage from slime/lava floors; green tint |
  | Computer area map | Whole map shown in gray on the automap |
  | Light amplification visor | 120 s; everything full bright |

  Timed power-ups flash in their last seconds, like the original.
- **Status bar:** ammo, health, arms, face, armor, keys, ammo counts; red, gold and
  green palette tints.
- **Line specials:** all 141 vanilla Doom/Doom II line types: doors (manual, switch,
  walk, gun, keyed, blazing, close-then-open), lifts and perpetual lifts, floors
  (lower, raise, raise by 24/32/512, raise by shortest texture, change texture,
  donut, crushing), ceilings (raise, lower, crush), crushers, stairs (normal and
  turbo), lights (on, off, brightest/darkest neighbour, blinking), teleporters,
  exits and secret exits, scrolling walls, and switches that pop back out.
- **Sector specials:** light flicker, blink, glow and fire; damaging floors (5, 10, 20
  per hit); the E1M8 exit floor; door closes after 30 s; door opens after 5 minutes.
- **Sound:** positional sound effects from the WAD's DMX lumps.
- **Flow:** death and restart, exits to the next map (and secret maps), inventory
  carried between maps, skill filtering, `-nomonsters`.
- **Skill:** five levels; the default is 1, the easiest, which halves damage taken
  and doubles ammo pickups like Doom's "I'm too young to die".
- **Cheat:** a hidden god-mode toggle on Z (not shown in the controls). With god mode
  on, you take no damage and the status-bar face shows glowing eyes. Turning it on
  plays the power-up chime; turning it off plays a switch clunk.
- **Settings file:** window size, fullscreen, render resolution scaling/size, texture
  filter/anisotropy, sector light mode, dynamic lights, brightmaps, GPU post-processing
  and default skill in `kdoom.cfg`.

<br>

# Not implemented

- **Music.** Doom stores music as MUS played on an OPL FM synth; playing it would need
  a synth emulator.
- **Menus, saving and loading, options screen.** Everything is set in `kdoom.cfg` or
  on the command line.
- **Intermission, finale and text screens.** Exiting goes straight to the next map, and
  there are no kill, item, secret or time statistics.
- **Multiplayer, demos, and typed cheat codes.** The only cheat is a hidden god-mode
  toggle on Z. kDOOM does not reproduce Doom's random number table or exact physics,
  so original demos cannot play back.
- **Sound propagation.** Monsters wake up when they see you or when you fire within
  their line of sight; gunfire does not travel through open rooms as in Doom.
- **Simplified monsters.** The Arch-vile's attack is direct damage with no fire
  column and no resurrection; Revenant missiles do not home; the Mancubus fires
  single fireballs; Lost Souls bite instead of charging; the Icon of Sin does not spawn
  monsters (killing its brain still ends the map).
- **Source-port formats:** Hexen and UDMF maps, Boom/MBF generalized linedefs,
  MBF sky transfers (define your own `SKY1` instead, see the tutorial), DEHACKED,
  MAPINFO, ACS, and extended, compressed or GL nodes.
- **Hardware world renderer and GLDEFS:** world geometry is software-rasterized into
  truecolor and post-processed on the GPU; dynamic lights and brightmaps are
  synthesized from built-in Doom projectiles/muzzle flashes and emissive texture
  names rather than GLDEFS or MAPINFO definitions.

<br>

# Code layout

| File | Purpose |
| --- | --- |
| `src/wad.c` | WAD files and lump directory (remembers which WAD each lump came from) |
| `src/gfx.c` | Palette, colormap, textures, flats, patches, sprites, animation (`ANIMATED`), switches (`SWITCHES`) |
| `src/map.c` | Doom-format map lumps, BSP point lookup, line geometry |
| `src/info.c` | Data table of every thing type (monsters, items, effects) |
| `src/mobj.c` | Objects: monster AI, movement, collision, hitscan, missiles, damage |
| `src/player.c` | Player movement, weapons, pickups, power-ups, use |
| `src/spec.c` | Line and sector specials: doors, lifts, floors, crushers, lights |
| `src/sound.c` | Sound effects through raylib audio |
| `src/render.c` | Software renderer |
| `src/automap.c` | Automap |
| `src/hud.c` | Weapon sprite, status bar, palette tint, power-up colormaps |
| `src/game.c` | Map loading, game tick, exits, death |
| `src/main.c` | Arguments, `kdoom.cfg`, raylib window, input and main loop |
| `kdoom.cfg` | Startup settings: window resolution and default skill |
| `res/` | Game icon (`icon.png`, `kdoom.ico`) and `kdoom.rc`, which embeds it in `kdoom.exe` on Windows (window, taskbar and Explorer) |

Every function body is at most 8 lines with no blank lines and no comments; the
Doxygen block above each function documents it.

<br>

# Credits

The engine is based on the original Doom by id Software. The kDOOM implementation is by Kevin Thomas.

<br>

# License

[MIT](https://github.com/mytechnotalent/kDOOM/blob/main/LICENSE)
