# Asset scripts and loading of textures and models

## Licenses

No artwork of Arx Fatalis may be in the repository, a release or an APK, neither original nor converted. That includes
textures, icons and loading screens made by the scripts, and files from texture packs. Images drawn from scratch by a
script are fine, with an entry in `COPYING`. Scripts, dialogs and other data of the original game are not allowed either.

## Scripts

Players run these on their own files, on Linux, Windows and macOS. Check:

- **Second run:** on the same input, and on its own output. Nothing is converted twice or changes again.
- **Leftovers:** files of an earlier run with other options are removed or replaced if they no longer fit.
- **Several inputs:** a later pack overrides an earlier one, together with everything derived from the replaced texture,
  such as its relief map.
- **Its own results as input:** installed `cel_shading/` textures are not originals. Existing `.ktx` files are kept.
- **Paths:** upper and lower case, backslashes, extra directories around `graph/`, `..` in an archive. Compare
  directories with the slash at the end, so that `foo/` does not match `foobar/`.
- **Kinds of images:** opaque images stored with alpha, almost black instead of black, very tall, very small, already
  large, broken. Icons (`[icon]`), interface and particle textures need their original size. Color keying differs between
  directories.
- **Threads:** a `zipfile.ZipFile` is not shared between them.
- **Output:** skipped and ignored files are reported and not counted as converted, and no empty directories are left.

Scripts that repair models must leave correct ones alone. Test that on all models of the original game, not only on the
ones that need the repair.

## Engine side

- The path has to be the one the engine loads from: `.ftl` models only from `game/graph/`. It falls back to the original
  without a warning, so a file in the wrong place looks like it works.
- Sizes, offsets and formats in a file come from the player's disk. Check them against the file size and the limits of
  the device, without overflow.
- If a converted file cannot be loaded, the original is used, and its size may differ.
- `res::path::set_ext()` asserts on extensions with more than one dot (such as `.relief.ktx`), which only shows in debug builds.
- A file that belongs to another one (relief map and texture) needs a check that both match.
