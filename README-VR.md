# Arx Libertatis VR

A virtual reality version of [Arx Libertatis](https://arx-libertatis.org/), the open source port of Arx Fatalis,
built on OpenXR. You see the world through your headset, your body follows the headset and controllers, you swing
your weapon to fight, hold up your shield to block, draw the runes in the air with your hand, and read the book and
notes in your hands.

This is an early release (0.1.0). Expect rough edges, and please report problems.

It runs on Windows with a PC VR headset, or directly on a Quest without a PC, see
[Installation on Quest](#installation-on-quest).

## Requirements for PC VR

- Windows 10 or 11, 64-bit.
- A PC VR headset with an **OpenXR runtime that supports OpenGL**:
  - **SteamVR** (any headset it supports, including Quest through Virtual Desktop, Steam Link or ALVR), or
  - the **Meta Quest PC app** (Quest Link with a cable or Air Link).
  - Not supported: Windows Mixed Reality's own runtime and Virtual Desktop's VDXR runtime (no OpenGL). With Virtual
    Desktop the game uses SteamVR instead, as long as SteamVR is installed.
- The game data of **Arx Fatalis** (Steam, GOG or CD), or the free demo. The data is not included.
- Controllers: Meta Touch, Valve Index, HTC Vive and Windows Mixed Reality controllers have bindings.

## Installation for PC VR

1. Extract the zip into a new folder, for example `C:\Games\ArxLibertatisVR`.
2. Make the game data available, either way:
   - If [Arx Libertatis](https://arx-libertatis.org/) is already installed with the game data, nothing is needed: the
     game finds the data through the registry.
   - Otherwise copy the `.pak` files of Arx Fatalis (`data.pak`, `data2.pak`, `loc.pak`, `sfx.pak`, `speech.pak` and
     the `*_default.pak` files if your copy has them) into the folder of `arx.exe`.
     See <https://arx.vg/data> for details and the demo.
3. Start your VR runtime (SteamVR, or Quest Link), then start `arx.exe`.

VR is on by default. Without a headset or runtime the game starts in the normal flat mode. Run `arx.exe --no-vr` to
play flat on purpose.

Saved games and settings are in `%USERPROFILE%\Saved Games\Arx Libertatis`, shared with a normal Arx Libertatis
install. Starting the normal Arx Libertatis rewrites `cfg.ini` without the `[vr]` section, which resets the VR
settings to their defaults.

## Installation on Quest

You need:

- A Quest 3, 3S or Pro. This fork is tested on a Quest 3.
- The game data of **Arx Fatalis** (Steam, GOG or CD), or the free demo, see <https://arx.vg/data>. It is not included.
- [Developer mode](https://developers.meta.com/horizon/documentation/native/android/mobile-device-setup/) turned on for
  the headset, and [adb](https://developer.android.com/tools/releases/platform-tools) or
  [SideQuest](https://sidequestvr.com/) on your computer.

### 1. Install the game

Download the `.apk` from the [releases of this fork](https://github.com/puzpuzpuz/ArxLibertatisVR/releases) and install
it with SideQuest or adb:

```
adb install -r ArxLibertatisVR-*.apk
```

The `.apk` of the original project does not have the changes of this fork, and it cannot load the `.ktx` textures made
below. If it is installed, adb reports `INSTALL_FAILED_UPDATE_INCOMPATIBLE`: uninstall it first with
`adb uninstall org.arxlibertatis.vr`. Your game data, settings and saved games in `/sdcard/ArxLibertatis` are kept.

### 2. Copy the game data

Copy all `.pak` files and the `misc` and `Graph` directories of Arx Fatalis to `/sdcard/ArxLibertatis` on the headset.
With adb, in the directory of Arx Fatalis:

```
adb shell mkdir -p /sdcard/ArxLibertatis
adb push *.pak misc Graph /sdcard/ArxLibertatis/
```

Then start the game on the headset, allow access to all files when it asks, and start it again. It is playable now, the
next steps make it look better.

### 3. Convert the HD textures (recommended)

Download these two packs, you don't need to unpack them. Together they replace 2,433 of the 2,474 textures of the game:

| Pack | Contents |
|---|---|
| [HD Texture Pack 2026 by Felldude](https://www.nexusmods.com/arxfatalis/mods/25) (Nexus Mods) | 1,551 HD textures |
| [`arx_enhanced.zip`](https://drive.google.com/file/d/1g-j7mMZLzz4LUTnKdDyhEPCjlMqkPXKC/view?usp=sharing) (Google Drive) | 1,051 HD textures, most of them not in the first pack, and 45 more detailed models |

The scripts in this repository convert the packs to ASTC, a compressed format that the GPU of the headset uses directly.
The textures then take about a quarter of the graphics memory, and the game runs faster. The scripts run on your
computer and need:

- Python 3.10+ with some packages: `pip install pillow numpy opencv-python-headless` (in a
  [virtual environment](https://docs.python.org/3/library/venv.html) if pip refuses to install them)
- [astcenc](https://github.com/ARM-software/astc-encoder/releases), either in the `PATH` or with
  `--astcenc /path/to/astcenc` added to the commands below

Clone or download this repository, and run in its directory:

```
python3 scripts/optimize-quest3-textures.py -o quest ArxHDTexture2026.zip arx_enhanced.zip
```

Use the names of the files you downloaded and keep the order, later packs replace the textures of earlier ones. The
results are in `quest/graph` and `quest/game`, about 1.3 GB. This took 3.5 minutes on a PC with 24 threads.

### 4. Make the cel shading textures (recommended)

This script draws flat colors and ink lines into the textures, and also the icons of items, spells and runes. The icons
are not in the HD packs, so first unpack the ones of the game with `arxunpak`, which comes with
[Arx Libertatis](https://arx-libertatis.org/):

```
arxunpak -o unpacked "/path/to/Arx Fatalis/data.pak" "/path/to/Arx Fatalis/data2.pak"
python3 scripts/cel-shade-textures.py --format ktx -o quest unpacked ArxHDTexture2026.zip arx_enhanced.zip
```

Leave out the packs if you don't use them. The results are in `quest/cel_shading`, about 1.3 GB. This took 10 minutes on
the same PC. The game only uses these textures while cel shading is on. `--line-width` and `--ink` change the lines,
`--help` lists all options.

### 5. Sharpen the loading screens (recommended)

The pictures shown while a level loads are small, most have 320x390 pixels, and they are not in the HD packs. This script
makes them three times larger and sharper, from the images of the game unpacked in the previous step:

```
python3 scripts/sharpen-loading-screens.py --format ktx -o quest unpacked
```

The results are also in `quest/graph`, about 38 MB. This took half a minute on the same PC.

### 6. Copy the textures to the headset

```
adb push quest/graph quest/game quest/cel_shading /sdcard/ArxLibertatis/
```

Restart the game. To go back to the original textures, delete the `.ktx` files in `Graph` and the `game` and
`cel_shading` directories on the headset.

The converted textures are made from the artwork of the game and of the packs: they are for your own use, don't share
them without the permission of their authors.

### Updating and troubleshooting

- Settings (`cfg.ini`), saved games (`save`) and the log (`arx.log`) are also in `/sdcard/ArxLibertatis`. They stay when
  you update or uninstall the game.
- New defaults don't change the settings you already have. If you played a version where cel shading was off by default,
  turn it on in Options → Video → Cel shading.

## Controls

The right hand is the main hand (Options → VR settings → Main hand switches it).

| Control | Action |
|---|---|
| Left stick | Move (towards your head, or the hand: VR settings) |
| Right stick | Turn (snap or smooth: VR settings) |
| Right stick click | Crouch (or just crouch down for real) |
| Left stick click | Sneak on/off |
| A | Jump; also changes level when the stairs icon shows on your left wrist, see below |
| B | Book (hold it to open the spell pages); closes the inventory |
| X | Inventory (above your left wrist); closes the book; hold it to point at objects with a beam, see below |
| Y / Menu | Game menu (pauses the game) |
| Right trigger | Click what you point at; in the world, tap it to enter magic mode |
| Right grip | Activate what you point at: doors, levers, talking, looting dead bodies |
| Left grip | Activate what the left hand points at; right click on panels |
| Grip on an object | Take it (short press), or hold to grab, carry and throw it; far objects fly to your hand when you flick it |
| Trigger while holding an object | Put it into the inventory |
| Left trigger | Potion wheel: move the hand towards a potion and let go to drink it |
| Grip and trigger | Make a fist to punch; on an item (out of combat), take the whole stack, in the world or in an inventory |

**Pointing at objects.** Hold X to show a beam from your right hand, or from the left one while the right hand holds a
weapon. The object it selects is highlighted and its name is shown. The trigger takes an item or activates anything else
(doors, levers, containers, talking), so you can pick up several items one after the other. The grip works as without
the beam: a short press takes, holding it grabs. The beam reaches 3.6 m, or 8.5 m with the Telekinesis spell (not for
characters), like in the original game. While X is held the trigger does not start magic. A short press of X still opens
the inventory, when you let go of it. Options → VR settings → Hold the inventory button to point turns this off.

**Changing level.** Walk on into the passage or the stairs that lead to another level. The game loads the level as soon as
you are in the passage. Until you have gone a few meters into the new level, the passage back only shows the stairs icon on
your left wrist: press A, or step back out of it, stop and walk into it again. The same goes for a game saved in such a
passage or right after arriving. Objects in your hands go into the inventory when the level changes.

**Weapons.** Reach over a shoulder and press the grip to draw your weapon into that hand. Swing to strike: faster, wider
swings hit harder. A heavy hit takes strength, which comes back in about three seconds (longer with two-handed weapons,
about one second for punches): until then your hits are weaker, however hard you swing. A normal punch does the full
damage of the original game, a light one less. A small gauge in the lower middle of the view shows the strength while it
comes back. One swing hits one enemy, the first one the blade touches, and slashing back is the next swing. Doors and
other objects are damaged once per swing. Enemies try to dodge your strikes, and attacking ends the Invisibility spell,
like in the original game. Hits that the armor of an enemy turns aside only tick in the hand and sound of metal or
cloth. The weapons of enemies hit where their blade is, and enemies hardly turn during a blow: step or lean out of its
way, best to your right, away from the hand with the weapon. VR settings → Melee combat → Classic brings back the rules
of the original game for enemy blows and for hits that are turned aside, without parries. A shield is on the arm
opposite the main hand. Held up towards an attacker it blocks part of a hit (the Defense skill helps; VR settings →
Physical shield block), but not of a blow that goes past it, like one at your head over a shield in front of the chest.
How you hold the weapon and put it away depends on VR settings → Weapon auto-hold:

- **Off (default on Quest):** the weapon (or bow) is only in your hand while you keep the grip pressed. Letting go puts
  it away at once, wherever your hand is; bringing it over the shoulder does not. To cast a spell with that hand (also
  a precast one), let go first.
- **On (default on PC):** the weapon stays in your hand without the grip. To put it away, reach over the shoulder, keep
  the hand still until the short vibration and press the grip again (letting go of it there works too, if you keep it
  pressed while you hold the weapon), or hold the weapon over the shoulder for a moment with the blade pointing back.

**Parrying.** Move your weapon into the way of an enemy's weapon at the moment the blow comes: the blades meet with a
ringing clash and a burst of sparks, the blow does no damage and the enemy reels back. Raising your shield at the last
moment, after it was down for half a second, does the same, also against claws, fists and bites. Your arm has to move
the weapon or raise the shield: turning towards an enemy or stepping with it already up only blocks a part. Then your
strength is back at once, and the gauge flashes blue for a second: a hit in this time (a riposte) always gets through
the armor and is a critical one. You can strike straight out of the parry, but one long sweep does not both parry and
hit. A weapon that is only held in the way takes a smaller part of the damage than a shield, with a dull thud. Waving it
around does not parry: wait more than half a second between two tries. A blade that already went past you is no longer
in the way, so you can strike back right after you avoided a blow. Trolls, golems and other large creatures lose the
blow, but do not reel back. A blow that you stop can wear the weapon or the shield a little, one that hits you can wear
everything you have equipped.

**Bow.** Draw the bow over a shoulder like a weapon. Bring the other hand near the bow to nock an arrow, press its
trigger to take the string, pull back and let go.

**Magic.** Tap the right trigger to enter magic mode (the hand glows). Hold the trigger and draw a rune, release,
draw the next one, then tap the trigger to cast. Hold the right grip while drawing to precast. The runes drawn show
on your right wrist. VR settings → Improved rune drawing (experimental) steadies the strokes.

**Torch.** A lit torch is held in the off hand. Bring it to your hip to hang it on the belt, grab it there to take it back. Playing seated, the game notices and also accepts your hand in front of and above the hip, as the chair is in the way.

**Book and notes** are held in your hands; point with the other hand and use the trigger. Naming a saved game shows a
keyboard next to the menu.

## VR settings

Options → VR settings: turning, snap angle or smooth speed, comfort vignette, melee combat (modern or classic), physical
shield block, improved rune drawing, weapon auto-hold, pointing with the inventory button, movement direction, main
hand, height, throw strength, and the desktop view (full screen, window or off; applied after a restart).

More settings are in the `[vr]` section of `cfg.ini`. The OpenXR runtime is chosen with `runtime=`:

- `auto` (default): the system default runtime, or SteamVR, or the Meta runtime, the first one with OpenGL support.
- `steamvr` or `meta`: that runtime.
- the full path to a runtime's `.json` manifest.

## Cel shading

Options → Video → Cel shading (`cel_shading=true` in the `[video]` section of `cfg.ini`) draws the game like a comic: light
in a few steps, ink outlines, slightly darker characters and torches that do not flicker. It is on by default on Quest. On
the desktop it is off by default and needs the Vulkan renderer (`renderer=Vulkan`).

The gauges, the bags and the containers are drawn in the same style, and in VR the inventory and the icons at the hands
are shown with more detail. These images come with the game, `scripts/draw-cel-shading-hud.py` draws them.

The flat colors and ink lines on the surfaces and on the icons of items, spells and runes are part of the textures. They
are not included, make them from the textures of the game or of a texture pack with a script. For Quest, see
[Make the cel shading textures](#4-make-the-cel-shading-textures-recommended). For the desktop the script needs Python with
Pillow, numpy and OpenCV (`opencv-python-headless`):

```
python3 scripts/cel-shade-textures.py --format png -o out <directory or .zip with graph>
```

Then copy `out/cel_shading` into the data directory of the game, next to `graph`. The original textures stay as they are and
are used again when the option is off. Without the new textures only the light, the colors, the outlines and the frames of
the interface change.

## Sharper loading screens

The loading screens of the game are small images that look blurry in VR. A script makes them larger and sharper. The
results are not included, as they are made from the artwork of the game. For Quest, see
[Sharpen the loading screens](#5-sharpen-the-loading-screens-recommended). For the desktop, unpack the images of the game
with `arxunpak` and run the script, which needs Python with Pillow, numpy and OpenCV (`opencv-python-headless`):

```
arxunpak -o unpacked "/path/to/Arx Fatalis/data.pak" "/path/to/Arx Fatalis/data2.pak"
python3 scripts/sharpen-loading-screens.py --format png -o out unpacked
```

Then copy `out/graph` into the data directory of the game. To go back to the original loading screens, delete the copied
`.png` files.

## Known issues

- An object held directly in the hand when saving floats in the air where it was after loading.
- The low polygon player body is close to your eyes; some armor may clip into the view.
- Only English tutorial texts name the VR controls.

## Troubleshooting for PC VR

The log is `%USERPROFILE%\Saved Games\Arx Libertatis\arx.log` (written when the game exits). Lines starting with
`OpenXR` show which runtime was used and why VR could not start.

- **The game starts flat:** start the VR runtime first. With Virtual Desktop, install SteamVR (or set
  `runtime=steamvr`).
- **No sound in the headset:** select the headset as the Windows audio output, or in Options → Audio.

## Physics

Physics is simulated with [Jolt Physics](https://github.com/jrouwe/JoltPhysics): the dead fall as ragdolls and move
when touched, your hands and weapons push items, thrown heavy items stagger enemies, and a sword cuts off the limb it
cuts across (horizontal cuts for the head, the torso and the legs, vertical ones for the arms) and the limb flies off.
The options are in the `[misc]` section of `cfg.ini`: `physics`, `ragdolls`, `limb_slicing`, `limb_slicing_all_npcs`
(also NPCs whose scripts turn gore off) and `brutal_mode` (more blood, slow motion when a killing blow cuts off a limb).

## License

Arx Libertatis VR is free software under the GNU General Public License version 3 or later, with the additional
terms of Arx Libertatis (see `COPYING.txt` and `LICENSE.txt`). The licenses of the libraries are in the `license`
folder, among them [Jolt Physics](https://github.com/jrouwe/JoltPhysics) (MIT, Copyright 2021 Jorrit Rouwe) and the
[OpenXR loader](https://github.com/KhronosGroup/OpenXR-SDK) (Apache 2.0). Arx Fatalis is a trademark of its owners; this project is not affiliated with Arkane Studios,
ZeniMax or Bethesda.
