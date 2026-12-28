# Builds and tests

GitHub Actions does not run for PRs of this fork, as the workflow only covers `master`. The checks have to be run
locally. Set these first:

```sh
main=<main checkout>             # has build/ and .android-deps/, both untracked
pr=<worktree of the PR>
base=<worktree of the base>      # only for comparisons
tmp=<temporary directory>
skill=<directory of this skill>
```

## VR tests

Needed for changes in `src/vr` and `src/math/Segment.h`. They take a few seconds and need neither a headset nor OpenXR,
only the GLM headers.

```sh
glm=$(sed -n 's/^GLM_INCLUDE_DIR:[A-Z]*=//p' "$main/build/android-arm64/CMakeCache.txt")
cmake -S "$pr/tests/vr" -B "$tmp/vr-tests" -DGLM_INCLUDE_DIR="$glm"
cmake --build "$tmp/vr-tests" -j && ctest --test-dir "$tmp/vr-tests" --output-on-failure
```

If the system has GLM installed, leave out `-DGLM_INCLUDE_DIR`. These tests cover the rules in the headers without the
engine. They do not cover how `VRCombat.cpp`, `VRControls.cpp` or `VRCamera.cpp` use them. If one fails, run the tests of
the base too: one had been failing on `vr` from before #17 until #21.

## Android build

Needed for every change in C++ code or shaders. It takes about a minute on a fast PC.

```sh
"$skill/scripts/configure-android.sh" "$main/build/android-arm64" "$pr" "$tmp/android" \
	&& cmake --build "$tmp/android" -j
```

The script takes the dependencies from the existing build in the main checkout and makes sure that VR and the item physics
are included. If there is no such build, say that the PR was not compiled.

For comparisons, configure and build `$base` in `$tmp/android-base` the same way. The build has warnings on `vr` too, so
look there before calling one new.

This is a unity build as C++20. To also find missing includes and code that needs C++20, compile each file on its own as
C++17, which is used with older versions of Boost. Compile all of them, as a changed header can break files that the PR
does not touch. That takes less time than the unity build on a PC with many cores:

```sh
"$skill/scripts/configure-android.sh" "$main/build/android-arm64" "$pr" "$tmp/separate" -DUNITY_BUILD=OFF \
	-DCXX_STD_VERSION=2017 \
	&& { ninja -C "$tmp/separate" -k 0 arx > "$tmp/separate.log" 2>&1; grep -E 'error:|^FAILED' "$tmp/separate.log"; }
tail -n 1 "$tmp/separate.log"     # shows if it ran to the end
```

Do the same in another directory with `-DUSE_OPENXR=OFF` added. For a single file, replace `arx` with its object, such as
`CMakeFiles/arx.dir/src/game/NPC.cpp.o`.

At `d908dbb07` four files on `vr` fail this way because of missing includes: `Dismemberment.cpp`, `Collisions.cpp`,
`VRControls.cpp` and `SDL2Window.cpp`. Without OpenXR it is the same except for `VRControls.cpp`, which is left out then.
An error that the PR adds to one of these files does not change this list. So build `$base` the same way in
`$tmp/separate-base` with the log `$tmp/separate-base.log`, and compare the errors without paths and line numbers:

```sh
for tree in separate-base separate; do
	grep 'error:' "$tmp/$tree.log" | sed -E 's#^.*/src/#src/#; s/:[0-9]+:[0-9]+:/:/' | sort > "$tmp/$tree.errors"
done
wc -l "$tmp"/*.errors     # an empty file means that the build did not run
diff "$tmp/separate-base.errors" "$tmp/separate.errors"
```

None of these builds compile the Direct3D 11 and OpenGL code, or `_WIN32` and other parts that are not for Android. Read
those parts, and list the Windows build as not checked.

## Shaders

All shaders of the Vulkan renderer are compiled with the Android build. After a change to `D3D11Shaders.h`:

```sh
python3 "$skill/scripts/shader-literals.py" "$pr/src/graphics/d3d11/D3D11Shaders.h"
```

Run it on the base too: a limit may have been exceeded before.

To see which shaders really changed, compare the generated headers with those of the base. They contain the SPIR-V as
text, which also shows the entry point, early depth tests, `OpKill` and the bindings.

```sh
cmake --build "$tmp/android-base" --target vulkan-shaders
diff -rq "$tmp/android-base/shaders/spirv" "$tmp/android/shaders/spirv"
```

A shader can also differ only in the order of its declarations. Then compare the `OpDecorate` and `OpExecutionMode`
lines and the number of instructions.

## Style

The style check fails on `vr` too, with about 180 old errors. Compare it with the base, without the line numbers:

```sh
for tree in android-base android; do
	cmake --build "$tmp/$tree" --target style 2>&1 | grep -E '\] \[[0-9]\]$' | sed -E 's/:[0-9]+:/:/' | sort > "$tmp/$tree.style"
done
wc -l "$tmp"/*.style     # an empty file means that the check did not run
diff "$tmp/android-base.style" "$tmp/android.style"
```

## Python scripts

Run them on a few small made-up files in a temporary directory, twice, see [scripts-assets.md](scripts-assets.md). Do not
run them on the user's game data or write into it. `python3 -m py_compile` only finds syntax errors.

## Only on the headset

Feel of the controls, sharpness, flicker, GPU time, OpenXR runtime behavior and Vulkan validation cannot be checked here.
Do not install a build on a connected headset unless the user asks for it.
