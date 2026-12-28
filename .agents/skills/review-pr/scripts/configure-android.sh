#!/usr/bin/env bash
# Configure an Android build of another source tree with the settings of an existing one.
#
# Usage: configure-android.sh <known-good build dir> <source dir> <new build dir> [cmake options...]
#
# The source tree under review has no dependencies of its own, so they are taken from the CMakeCache.txt of a build that
# works. Fails if the result has no VR support or no item physics: CMake leaves out src/vr or a part of src/physics
# without an error if it does not find OpenXR or Jolt. After a failure the new directory cannot be built, and the script
# can be run again with the same one. Add -DUSE_OPENXR=OFF or -DUSE_JOLT=OFF to build without them on purpose, and
# -DUNITY_BUILD=OFF to compile each file on its own.

set -euo pipefail

if [ $# -lt 3 ]; then
	sed -n '2,11s/^# \{0,1\}//p' "$0" >&2
	exit 2
fi

cache=$1/CMakeCache.txt
source=$2
build=$3
shift 3
options=" $* "

if [ ! -f "$cache" ]; then
	echo "No such file: $cache" >&2
	exit 1
fi
if [ -e "$build/CMakeCache.txt" ]; then
	echo "Already configured, use a new directory: $build" >&2
	exit 1
fi

names='CMAKE_TOOLCHAIN_FILE|CMAKE_BUILD_TYPE|CMAKE_FIND_ROOT_PATH|CMAKE_PREFIX_PATH|ANDROID_[A-Z_]+'
names+='|[A-Za-z0-9_]+_ROOT_DIR|DXC_EXECUTABLE|OpenXR_(INCLUDE_DIR|LIBRARY)|USE_[A-Z0-9_]+|BUILD_[A-Z_]+|ICON_TYPE'

settings=()
while IFS= read -r line; do
	name=${line%%:*}
	settings+=("-D$name=${line#*=}")
done < <(grep -E "^($names):[A-Z]+=." "$cache" | grep -v -E -- '-NOTFOUND$|:INTERNAL=')

log=$(mktemp)
trap 'rm -f "$log"' EXIT

# Without these files neither cmake --build nor ninja builds the directory by accident. There was no cache before.
discard() {
	rm -f "$build/CMakeCache.txt" "$build/build.ninja"
}

if ! cmake -S "$source" -B "$build" -G Ninja "${settings[@]}" "$@" > "$log" 2>&1; then
	tail -n 40 "$log" >&2
	discard
	exit 1
fi
sed -n '/^Configuration:/,/^$/p' "$log"

# Usage: require <cmake option> <name in the list of features> <sources that are left out without it>
require() {
	case "$options" in
		*" -D$1=OFF "*) return ;;
	esac
	if ! grep -q -F "$2" "$log"; then
		echo "Configured without $2: $3 would not be compiled" >&2
		discard
		exit 1
	fi
}
require USE_OPENXR 'VR (OpenXR)' 'src/vr'
require USE_JOLT 'physics (Jolt)' 'a part of src/physics'
