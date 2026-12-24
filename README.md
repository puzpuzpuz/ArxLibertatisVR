            _______________________
           /\                      \
           \_|         Arx         |
             |      Libertatis     |
             |   __________________|__
              \_/____________________/


Cross-platform port of Arx Fatalis, a first-person role-playing game

Arx Libertatis is based on the publicly released [Arx Fatalis source code](https://web.archive.org/web/20180105233341/https://www.arkane-studios.com/uk/arx_downloads.php).
The source code is available under the GPLv3+ license with some additional terms - see the COPYING and LICENSE files for details.

## Arx Libertatis VR

[ArxLibertatisVR](https://github.com/cmpayc/ArxLibertatisVR) adds virtual reality support, built on OpenXR: your body
follows the headset and controllers, you swing your weapon to fight, hold up your shield to block, draw the runes in the
air with your hand, and read the book and notes in your hands. Physics is simulated with
[Jolt Physics](https://github.com/jrouwe/JoltPhysics): ragdolls, items pushed by the hands and weapons, and limbs cut
off where the blade cuts.

This fork of it is about playing on a Meta Quest, without a PC. Its goals are:

* **A smooth game**: a steady 72 fps on Quest 3, with a renderer made for the GPU of the headset.
* **Better visuals on Quest**: dynamic shadows, normal maps, HD textures in a format the headset can use directly, and
  [cel shading](#cel-shading).
* **A better user interface and experience in VR**, such as a HUD that is sharp in the headset.

To play:

* **Quest, standalone:** see [Installation on Quest](#installation-on-quest).
* **PC VR** (SteamVR or Quest Link): use the [Windows releases](https://github.com/cmpayc/ArxLibertatisVR/releases) of
  the original project.
* **Controls, settings and known issues** of both: [README-VR.md](README-VR.md)

The VR code is in `src/vr/` and is built with the `USE_OPENXR` CMake option (on by default, Windows and Android only).

### Cel shading

The Quest version draws the game like a comic by default: light in a few steps, flat colors, ink outlines and a HUD in that
style. Left without it, right with it, taken on a Quest 3:

![A guard next to a torch, without and with cel shading](https://github.com/user-attachments/assets/545d29a8-32b9-473b-ac40-2bc85dce8f1b)

![Two goblins in the dungeon, without and with cel shading](https://github.com/user-attachments/assets/59d11e05-8059-4042-86d9-241b166d996d)

To get the flat colors and ink lines on the surfaces, make the
[textures for it](#4-make-the-cel-shading-textures-recommended). Without them only the light, the colors, the outlines and
the frames of the HUD change.

You can turn it off in Options → Video → Cel shading, also while playing. It takes 0.5 to 1.9 ms more GPU time per frame
on a Quest 3, so also try that if the game does not run smoothly.

### Installation on Quest

You need:

* A Quest 3, 3S or Pro. This fork is tested on a Quest 3.
* The game data of **Arx Fatalis** (Steam, GOG or CD), or the free demo, see <https://arx.vg/data>. It is not included.
* [Developer mode](https://developers.meta.com/horizon/documentation/native/android/mobile-device-setup/) turned on for
  the headset, and [adb](https://developer.android.com/tools/releases/platform-tools) or
  [SideQuest](https://sidequestvr.com/) on your computer.

#### 1. Install the game

Download the `.apk` from the [releases of this fork](https://github.com/puzpuzpuz/ArxLibertatisVR/releases) and install
it with SideQuest or adb:

    $ adb install -r ArxLibertatisVR-*.apk

The `.apk` of the original project does not have the changes of this fork, and it cannot load the `.ktx` textures made
below. If it is installed, adb reports `INSTALL_FAILED_UPDATE_INCOMPATIBLE`: uninstall it first with
`adb uninstall org.arxlibertatis.vr`. Your game data, settings and saved games in `/sdcard/ArxLibertatis` are kept.

#### 2. Copy the game data

Copy all `.pak` files and the `misc` and `Graph` directories of Arx Fatalis to `/sdcard/ArxLibertatis` on the headset.
With adb, in the directory of Arx Fatalis:

    $ adb shell mkdir -p /sdcard/ArxLibertatis
    $ adb push *.pak misc Graph /sdcard/ArxLibertatis/

Then start the game on the headset, allow access to all files when it asks, and start it again. It is playable now, the
next steps make it look better.

#### 3. Convert the HD textures (recommended)

Download these two packs, you don't need to unpack them. Together they replace 2,433 of the 2,474 textures of the game:

| Pack | Contents |
|---|---|
| [HD Texture Pack 2026 by Felldude](https://www.nexusmods.com/arxfatalis/mods/25) (Nexus Mods) | 1,551 HD textures |
| [`arx_enhanced.zip`](https://drive.google.com/file/d/1g-j7mMZLzz4LUTnKdDyhEPCjlMqkPXKC/view?usp=sharing) (Google Drive) | 1,051 HD textures, most of them not in the first pack, and 45 more detailed models |

The scripts in this repository convert the packs to ASTC, a compressed format that the GPU of the headset uses directly.
The textures then take about a quarter of the graphics memory, and the game runs faster. The scripts run on your
computer and need:

* Python 3.10+ with some packages: `pip install pillow numpy opencv-python-headless` (in a
  [virtual environment](https://docs.python.org/3/library/venv.html) if pip refuses to install them)
* [astcenc](https://github.com/ARM-software/astc-encoder/releases), either in the `PATH` or with
  `--astcenc /path/to/astcenc` added to the commands below

Clone or download this repository, and run in its directory:

    $ python3 scripts/optimize-quest3-textures.py -o quest ArxHDTexture2026.zip arx_enhanced.zip

Use the names of the files you downloaded and keep the order, later packs replace the textures of earlier ones. The
results are in `quest/graph` and `quest/game`, about 1.3 GB. This took 3.5 minutes on a PC with 24 threads.

#### 4. Make the cel shading textures (recommended)

This script draws flat colors and ink lines into the textures, and also the icons of items, spells and runes. The icons
are not in the HD packs, so first unpack the ones of the game with `arxunpak`, which comes with
[Arx Libertatis](https://arx-libertatis.org/):

    $ arxunpak -o unpacked "/path/to/Arx Fatalis/data.pak" "/path/to/Arx Fatalis/data2.pak"
    $ python3 scripts/cel-shade-textures.py --format ktx -o quest unpacked ArxHDTexture2026.zip arx_enhanced.zip

Leave out the packs if you don't use them. The results are in `quest/cel_shading`, about 1.3 GB. This took 10 minutes on
the same PC. The game only uses these textures while cel shading is on. `--line-width` and `--ink` change the lines,
`--help` lists all options.

#### 5. Copy the textures to the headset

    $ adb push quest/graph quest/game quest/cel_shading /sdcard/ArxLibertatis/

Restart the game. To go back to the original textures, delete the `.ktx` files in `Graph` and the `game` and
`cel_shading` directories on the headset.

The converted textures are made from the artwork of the game and of the packs: they are for your own use, don't share
them without the permission of their authors.

#### Updating and troubleshooting

* Settings (`cfg.ini`), saved games (`save`) and the log (`arx.log`) are also in `/sdcard/ArxLibertatis`. They stay when
  you update or uninstall the game.
* New defaults don't change the settings you already have. If you played a version where cel shading was off by default,
  turn it on in Options → Video → Cel shading.

## Contact

Website: [arx-libertatis.org](https://arx-libertatis.org/)

Bug Tracker: [bugs.arx-libertatis.org](https://bugs.arx-libertatis.org/)

IRC: \#arx on libera.chat

Wiki: [wiki.arx-libertatis.org](https://wiki.arx-libertatis.org/)

Reddit: [/r/ArxFatalis/](https://old.reddit.com/r/ArxFatalis/)

## Dependencies

* A **C++ 17** compiler (GCC 7+, Clang 5+, MSVC 19.15+ aka Visual Studio 2017 15.8+)
* **[CMake](https://cmake.org/) 3.12**+ (compile-time only)
* **[zlib](https://zlib.net/)**
* **[Boost](https://www.boost.org/) 1.58**+ (headers only¹)
* **[GLM](https://glm.g-truc.net/) 0.9.9.7**+
* **[FreeType](https://freetype.org/) 2.3.0**+
* **OpenAL 1.1**+ ([OpenAL Soft](https://openal-soft.org/) strongly recommended!)
* **iconutil** (from Xcode) or **[icnsutil](https://github.com/pornel/libicns)** (macOS only)

1. Systems without Win32 or POSIX filesystem support will also need the `filesystem` and `system` libraries from Boost.

### Renderer

There is currently a single rendering backend for OpenGL:

* **[SDL](https://libsdl.org/)** **1.2.10**+ *or* **2.0.0**+
* **OpenGL 1.5**+ (OpenGL 2.1 or newer is recommended) *or* **OpenGL ES-CM 1.x**¹
* **[libepoxy](https://github.com/anholt/libepoxy) 1.2**+ (recommended) *or* **[GLEW](http://glew.sourceforge.net/) 1.5.2**+

1. OpenGL ES support requires libepoxy

### Crash Reporter

Arx Libertatis comes with an optional gui crash reporter which has additional dependencies:

* **[Qt](https://www.qt.io/) 4.7**+, **5** or **6** (`QtCore`, `QtConcurrent`¹, `QtGui` and `QtWidgets`¹ libraries)
* **[libcurl](https://curl.haxx.se/libcurl/) 7.20.0**+ (not required on Windows)
* **GDB** (Linux-only, optional, run-time only)
* **DbgHelp** (Windows-only)

1. Qt 5 only

While the crash reporter can be run without GDB, it's main usefulness comes from generating and submitting detailed back-traces in the event of a crash. On non-Windows systems we use GDB, the GNU Debugger, to accomplish that. If you want to help out the arx project, please install GDB before running arx. GDB is however purely a run-time dependency and is not needed when building the crash reporter.

### Tests

Building and running tests has additional dependencies:

* **[CppUnit](https://freedesktop.org/wiki/Software/cppunit/)**

### Git Build Dependencies

Building checkouts from git on their own requires additional dependencies:
* **[Inkscape](https://inkscape.org/)**
* **[ImageMagick](https://imagemagick.org/)**
* **[OptiPNG](http://optipng.sourceforge.net/)**

These are needed to render and scale the SVG icons, which currently only render correctly in Inkscape. Release and development snapshot source tarballs include pre-built icon files and do not need these dependencies to build.

To avoid the Inkscape (as well as ImageMagick and OptiPNG) dependency for git builds, pre-built icons can be downloaded from https://arx-libertatis.org/files/data/ or the [ArxLibertatisData](https://github.com/arx/ArxLibertatisData/) repository. The required data version is listed in the VERSION file. Place `arx-libertatis-data-$version` directory into the build directory or tell the build system about it's location using the `DATA_FILES` CMake variable (`-DDATA_FILES=…` on the command-line).

Alternatively, icons can be disabled by setting the `ICON_TYPE` CMake variable to `none`. See **OPTIONS.md** for other supported icon type values.

## Compile and install

For Linux run:

    $ mkdir build && cd build
    $ cmake ..
    $ make

The default build settings are tuned for users - if you plan to make changes to Arx Libertatis you should append the `-DDEVELOPER=1` option to the `cmake` command to enable tests, debug checks and fast incremental builds.

To install the binaries system-wide, run as root:

    # make install

Alternatively you can run the game by specifying the full path to the `arx` binary in the `build` directory.

The wiki has more detailed instructions on [compiling under Linux](https://wiki.arx-libertatis.org/Downloading_and_Compiling_under_Linux).

Getting all the dependencies set up for Windows is more tricky. Pre-built dependencies are available in the [ArxWindows repository](https://github.com/arx/ArxWindows) and [instructions on how to use them](https://wiki.arx-libertatis.org/Downloading_and_Compiling_under_Windows) are available on the wiki.

### Build options:

* `BUILD_TOOLS` (default: `ON`): Build tools
* `BUILD_TOOLS_MERGED` (default: `ON`): Merge tools into a single binary
* `BUILD_IO_LIBRARY` (default: `ON`): Build helper library for the Blender plugin
* `BUILD_CRASHHANDLER` (default: `ON`): Enable the built-in crash handler (default OFF for macOS)
* `BUILD_CRASHREPORTER` (default: `ON`): Build the Qt crash reporter gui - requires `BUILD_CRASHHANDLER` (default OFF for macOS)
* `BUILD_PROFILER` (default: `OFF`¹): Build the profiler GUI
* `BUILD_TESTS` (default: `OFF`²): Build tests that can be run using `make check`
* `BUILD_ALL` (default: `OFF`): Enable all the BUILD_* options above by default - they can still be disabled individually
* `UNITY_BUILD` (default: `ON`): Unity build (faster build, better optimizations but no incremental build)
* `CMAKE_BUILD_TYPE` (default: `Release`): Set to `Debug` for debug binaries
* `DEBUG` (default: `OFF`³): Enable debug output and runtime checks
* `DEBUG_GL` (default: `OFF`⁴): Enable OpenGL debug output by default
* `DEBUG_EXTRA` (default: `OFF`): Expensive debug options
* `RUN_TESTS` (default: `OFF`⁵): Automatically run tests
* `RUN_TARGET` (default: (none): Wrapper to run binaries produced in the build process
* `DEVELOPER` (default: `OFF`): Enable build options suitable for developers⁶
* `BUILD_PROFILER_INSTRUMENT` (default: `OFF`): Add profiling instructions to the main arx binary

1. Enabled automatically if `BUILD_ALL` or `BUILD_PROFILER_INSTRUMENT` is enabled
2. Enabled automatically if `BUILD_ALL` or `DEVELOPER` is enabled
3. Enabled automatically if `CMAKE_BUILD_TYPE` is set to `Debug` or if `DEVELOPER` is enabled.
4. Enabled automatically if `DEBUG` is enabled. If disabled, OpenGL debug output can be enabled at run-time using the `--debug-gl` command-line option.
5. Enabled automatically if `DEVELOPER` is enabled unless cross-compiling without `RUN_TARGET` set
6. Currently this disables `UNITY_BUILD` and enables `DEBUG`, `BUILD_TESTS`, `RUN_TESTS` and `FASTLINK` for faster incremental builds and improved debug checks, unless those options have been explicitly specified by the user.

Install options:

* `CMAKE_INSTALL_PREFIX` (default: `/usr/local` on UNIX and `C:/Program Files` on Windows): Where to install Arx Libertatis

Set options by passing `-D<option>=<value>` to `cmake`.

Backends that are not available are disabled by default. The `cmake` run should display a summary of the enabled backends at the end.

Advanced options not listed here are documented in **OPTIONS.md**.

## Data file, config and savegame locations

You will need to [get either the full game or demo data of Arx Fatalis](https://arx.vg/data).

Where arx will look for data files and write config and save files depends on the operating system and environment - the wiki has a page detailing the [full data directory detection algorithm](https://arx.vg/paths).

**For Unix-like systems**:
The game will try to rename all used files in the user directory (but not the data directory) to lowercase on the first run. System-wide installations with case-sensitive filesystems always need to manually rename the files to lowercase. The `arx-install-data` script can be used to install the data files, convert them to lowercase and verify that all required files are present.

To print all directories searched by arx, run

    $ arx --list-dirs

By default, user, config and data files will be loaded from and saved to standard system locations depending on the OS:

**Windows**:
* user and config dir:<br>
*XP*: `%USERPROFILE%\My Documents\My Games\Arx Libertatis`<br>
*Vista* and up: `%USERPROFILE%\Saved Games\Arx Libertatis`
* data dir: location stored in `HKCU\Software\ArxLibertatis\DataDir` or `HKLM\Software\ArxLibertatis\DataDir` registry keys

**macOS**:
* user and config dir: `~/Library/Application Support/ArxLibertatis/`
* data dir: `/Applications/ArxLibertatis/`

**Linux** and others:
* user dir: `~/.local/share/arx/`
* config dir: `~/.config/arx/`
* data dir: `/usr/share/games/arx/`, `/usr/local/share/games/arx/` and more

Arx will also try to load data files from the directory containing the game executable.

To use the current working directory for user, config and data files (e.g. for a portable install) run the game as

    $ arx --no-data-dir --user-dir=. --config-dir=.

## Run

Provided the data files are installed at the correct location, you can simply play the game using the installed shortcut or by running

    $ arx

See the `arx --help` and `man arx` output for more details.

## Tools

* `arxunpak [options] <pakfile> [<pakfile>...]` <br>
  Extracts Arx Fatalis .pak files containing the game assets. <br>
  See the `arxunpak --help` and `man arxunpak` output for more details.

* `arxunpak [options] [--all]` <br>
  Extracts all game assets. <br>
  See the `arxunpak --help` and `man arxunpak` output for more details.

* `arxsavetool <command> <savefile> [<options>...]` - commands are:
  * `extract <savefile>` <br>
    Extract the contents of the given savefile to the current directory
  * `add <savefile> [<files>...]` <br>
    Add files to a savefile, create it if needed
  * `fix <savefile>` <br>
    Fix savegame issues created by previous builds of Arx Libertatis
  * `view <savefile> [<ident>]` <br>
    Print savegame information - leave out `<ident>` to list root files

## Scripts

The `arx-install-data` script can extract and install the game data under Linux and FreeBSD from the CD, demo, [GOG.com](https://www.gog.com/) installer or any Arx Fatalis install (such as on Steam) - simply run it and follow the GUI dialogs. Also see the [wiki page on installing the game data under non-Windows systems](https://arx.vg/install-data).

Or, if you prefer a command-line interface, run it as

    $ arx-install-data --cli

More options and required tools (depending on the source file) are documented in the help output:

    $ arx-install-data --help

## Developer information

New contributors should first read the CONTRIBUTING.md file.

To build developer documentation (doxygen), run this from the build directory:

    $ make doc

To check for coding style problems, run the following: (requires python)

    $ make style
