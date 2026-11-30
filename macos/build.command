#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
if [[ $(uname -m) != arm64 ]]; then
    echo "Build under native Apple Silicon macOS." >&2
    exit 1
fi

# Pin the DDC implementation that can address a sink off the Mac desktop.
revision=9d75fb6c407ac60dc77a9e32c43d60fd0e6d1612
out="$PWD/build/macos"
dep="$out/m1ddc-$revision"
mkdir -p "$out"
scratch=$(mktemp -d "$out/compile.XXXXXXXX")
trap 'rm -rf "$scratch"' EXIT
if [[ ! -d "$dep/.git" ]]; then
    staging="$scratch/checkout"
    mkdir "$staging"
    git -C "$staging" init -q
    git -C "$staging" fetch -q --depth=1 https://github.com/waydabber/m1ddc.git "$revision"
    git -C "$staging" checkout -q --detach FETCH_HEAD
    mv "$staging" "$dep"
fi
# Build from the pinned Git objects, including on repeat/offline builds.
git --no-replace-objects -C "$dep" archive "$revision" -- headers sources LICENSE | tar -x -C "$scratch"
export MACOSX_DEPLOYMENT_TARGET=13.0
xcrun clang -Wall -Wextra -Werror -fobjc-arc macos/WatchPolicy.m macos/tests/WatchPolicyTests.m \
    -framework Foundation -o "$out/watch-policy-tests"
"$out/watch-policy-tests"
for unit in avservice i2c ioregistry; do
    xcrun clang -Wall -Wextra -Werror -fmodules -I"$scratch/headers" -c "$scratch/sources/$unit.m" -o "$scratch/$unit.o"
done
app="$out/Shared Display Switcher.app"
mkdir -p "$app/Contents/"{MacOS,Resources}
cp macos/Info.plist "$app/Contents/Info.plist"
cp LICENSE "$app/Contents/Resources/LICENSE"
cp "$scratch/LICENSE" "$app/Contents/Resources/m1ddc-LICENSE"
# The C structures returned by m1ddc use manual Objective-C memory management.
xcrun clang -Wall -Wextra -Werror -fmodules -I"$scratch/headers" -c macos/MonitorInput.m -o "$out/MonitorInput.o"
xcrun clang -Wall -Wextra -Werror -fobjc-arc -fmodules macos/{Desktop,Switcher,WatchPolicy}.m "$out/MonitorInput.o" \
    "$scratch"/{avservice,i2c,ioregistry}.o -framework AppKit -framework IOKit -framework CoreDisplay \
    -framework CoreGraphics -o "$app/Contents/MacOS/SharedDisplaySwitcher"
codesign --force --options runtime --sign - "$app"
echo "$app"
