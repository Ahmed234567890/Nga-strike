#!/bin/sh
# Fetch the MuJoCo runtime used by the optional nga_strike_mj target.
#
# MuJoCo is Apache-2.0 and is NOT committed to this repository. The default
# build (nga_strike) compiles src/physics/ragdoll.c as no-op stubs and needs
# nothing from this script. Run it once to populate third_party/mujoco, then build with:
#
#   ./tools/fetch_mujoco.sh
#   ninja nga_strike_mj
#
# Pinned to 4.0.1 so a build is reproducible; bump VERSION and both checksums
# together when upgrading.
set -eu

VERSION=4.0.1
ROOT=$(CDPATH= cd -- "$(dirname "$0")/.." && pwd)
DEST="$ROOT/third_party/mujoco"

case "$(uname -m)" in
    x86_64)  ARCH=x86_64;  SHA256=8df1308b2900a4ed6c18717ebbc9d66d53ab3fe7a4da860a7d5b21f94607299d ;;
    aarch64) ARCH=aarch64; SHA256=e16dc0ed24d31279bce674bd03b9f8ef75f209d1189befe67b7c3b366978a6b3 ;;
    arm64)   ARCH=aarch64; SHA256=e16dc0ed24d31279bce674bd03b9f8ef75f209d1189befe67b7c3b366978a6b3 ;;
    *) echo "fetch_mujoco: unsupported architecture $(uname -m)" >&2; exit 1 ;;
esac

TARBALL="mujoco-$VERSION-linux-$ARCH.tar.gz"
URL="https://github.com/google-deepmind/mujoco/releases/download/$VERSION/$TARBALL"

if [ -f "$DEST/include/mujoco/mujoco.h" ] && [ -e "$DEST/lib/libmujoco.so" ]; then
    echo "MuJoCo $VERSION already present in third_party/mujoco"
    exit 0
fi

TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT INT TERM

echo "Downloading $URL"
curl -fL --max-time 300 -o "$TMP/$TARBALL" "$URL"

ACTUAL=$(sha256sum "$TMP/$TARBALL" | cut -d' ' -f1)
if [ "$ACTUAL" != "$SHA256" ]; then
    echo "fetch_mujoco: checksum mismatch" >&2
    echo "  expected $SHA256" >&2
    echo "  actual   $ACTUAL" >&2
    exit 1
fi

tar -xzf "$TMP/$TARBALL" -C "$TMP"

mkdir -p "$DEST"
rm -rf "$DEST/include" "$DEST/lib"
cp -a "$TMP/mujoco-$VERSION/include" "$DEST/include"
cp -a "$TMP/mujoco-$VERSION/lib" "$DEST/lib"
cp "$TMP/mujoco-$VERSION/LICENSE" "$DEST/LICENSE"

echo "MuJoCo $VERSION installed in third_party/mujoco"
echo "Build the physics variant with: ninja nga_strike_mj"
