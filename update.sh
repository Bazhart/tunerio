#!/bin/bash
# Rebuild Tunerio and install it. Run this after any change:
#     ./update.sh
#
# Then restart your DAW - it keeps the old binary loaded for as long as it
# is running, so nothing changes underneath an open project.

set -euo pipefail
cd "$(dirname "$0")"

PROJECT_DIR="$(pwd)"

# Build outside the project. If this folder is iCloud-synced (e.g. on Desktop),
# sync drops conflicted duplicates ("PkgInfo 2") into built bundles, which
# breaks code signing. Only source belongs in a synced folder.
WORK_DIR="$HOME/Library/Caches/Tunerio"
BUILD_DIR="$WORK_DIR/build"
JUCE_DIR="$WORK_DIR/JUCE"
DIST_DIR="$PROJECT_DIR/dist"
AU_DIR="$HOME/Library/Audio/Plug-Ins/Components"
STAGE="$(mktemp -d /tmp/tunerio-stage.XXXXXX)"   # outside iCloud, so codesign is happy
trap 'rm -rf "$STAGE"' EXIT

VERSION=$(grep -m1 'project(Tunerio VERSION' CMakeLists.txt | sed 's/.*VERSION \([0-9.]*\).*/\1/')

echo "=== Tunerio $VERSION ==="

# ---------------------------------------------------------------- build -----
mkdir -p "$WORK_DIR"

if [ ! -f "$JUCE_DIR/CMakeLists.txt" ]; then
    echo "fetching JUCE (one time)..."
    git clone --depth 1 --branch 8.0.6 https://github.com/juce-framework/JUCE.git "$JUCE_DIR" \
        > /dev/null 2>&1
fi

if [ ! -f "$BUILD_DIR/CMakeCache.txt" ]; then
    echo "configuring (one time)..."
    cmake -B "$BUILD_DIR" -S "$PROJECT_DIR" -G "Unix Makefiles" \
          -DCMAKE_BUILD_TYPE=Release \
          -DCMAKE_OSX_ARCHITECTURES="x86_64;arm64" \
          -DTUNERIO_JUCE_DIR="$JUCE_DIR" > /dev/null
fi

echo "building..."
if ! cmake --build "$BUILD_DIR" -j 8 > "$STAGE/build.log" 2>&1; then
    echo
    echo "BUILD FAILED - nothing was installed, your DAW still has the last good version:"
    grep -E "error:" "$STAGE/build.log" | head -20
    exit 1
fi

ART="$BUILD_DIR/Tunerio_artefacts/Release"

# --------------------------------------------------------------- package ----
# ditto + xattr + sign has to happen off the iCloud-synced Desktop, otherwise
# codesign trips over Finder metadata that keeps getting re-added
mkdir -p "$DIST_DIR"

# iCloud leaves conflicted copies ("Tunerio 2.vst3") lying about in synced
# folders - clear them out so they never get mistaken for the real thing
find "$PROJECT_DIR" \( -name "* 2" -o -name "* 2.*" -o -name "* 3" -o -name "* 3.*" \) \
     -maxdepth 3 -exec rm -rf {} + 2>/dev/null || true

for BUNDLE in "VST3/Tunerio.vst3" "AU/Tunerio.component" "Standalone/Tunerio.app"; do
    NAME="$(basename "$BUNDLE")"
    [ -e "$ART/$BUNDLE" ] || continue

    ditto --norsrc --noextattr "$ART/$BUNDLE" "$STAGE/$NAME"
    xattr -cr "$STAGE/$NAME"
    codesign --force --deep -s - "$STAGE/$NAME" 2>/dev/null
    codesign -v "$STAGE/$NAME" 2>/dev/null || { echo "  ! $NAME did not sign"; }

    # the Audio Unit is installed straight from the staging folder, so there is
    # no reason to keep a second copy syncing to iCloud
    if [ "$NAME" != "Tunerio.component" ]; then
        rm -rf "${DIST_DIR:?}/$NAME"
        ditto "$STAGE/$NAME" "$DIST_DIR/$NAME"
    fi
done

# --------------------------------------------------------------- install ----
mkdir -p "$AU_DIR"
rm -rf "$AU_DIR/Tunerio.component"
ditto "$STAGE/Tunerio.component" "$AU_DIR/Tunerio.component"
echo "installed  Audio Unit  -> $AU_DIR"

VST3_INSTALLED=""
for TARGET in "$HOME/Library/Audio/Plug-Ins/VST3" "/Library/Audio/Plug-Ins/VST3"; do
    if [ -w "$TARGET" ]; then
        rm -rf "${TARGET:?}/Tunerio.vst3"
        ditto "$STAGE/Tunerio.vst3" "$TARGET/Tunerio.vst3"
        echo "installed  VST3        -> $TARGET"
        VST3_INSTALLED="yes"
        break
    fi
done

# let the system notice the rebuilt Audio Unit
killall -9 AudioComponentRegistrar > /dev/null 2>&1 || true

echo
if [ -z "$VST3_INSTALLED" ]; then
    echo "VST3 not installed - both plug-in folders are owned by root."
    echo "Run this once and every future update goes in without a password:"
    echo
    echo "    sudo chown -R \"$USER\":staff \"$HOME/Library/Audio/Plug-Ins/VST3\""
    echo
    echo "Until then, copy it by hand:"
    echo "    sudo cp -R \"$DIST_DIR/Tunerio.vst3\" /Library/Audio/Plug-Ins/VST3/"
    echo
fi

echo "Done. Restart your DAW to pick this up - it holds the old binary in"
echo "memory while it is running. Your projects keep their settings; the"
echo "plug-in ID never changes, so instances reload as they were."
