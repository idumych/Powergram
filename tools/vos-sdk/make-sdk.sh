#!/bin/sh
# make-sdk.sh (from the beos-app-platforms skill) — a link-time SDK for VitruvianOS 0.7.0 from V\OS's own packages (vos for the
# libraries, vos-dev for headers and vos.pc, vos-buildtools for rc/xres/resattr), so an app can
# be compiled, linked and packaged as a .deb without a VitruvianOS machine.
#
#   sh tools/vos-sdk/make-sdk.sh [WORK_DIR]        (default ./.vos-sdk)
#   . WORK_DIR/sdk/env.sh && TD_ROOT=<tdlib> sh packaging/build-deb.sh
#
# Needs curl, sha256sum and dpkg-deb (Arch: pacman -S dpkg). Runs on amd64 or arm64; for the
# release .debs, build in Debian trixie (V\OS's userland, glibc 2.41), as deb.yml does.
#
# None of these libraries go into the package: the app uses the ones installed on
# VitruvianOS. The link proves every symbol the app needs is exported by 0.7.0.
set -eu

VOS_VERSION=0.7.0
# The repo's stable-nightly build of 0.7.0 (commit 91a15a1; git250, the first pin, was pruned).
# The repo has no release suite, so the debs are pinned by hash.
# shortcut: fails once the repo prunes this build; then pin the newest build of the tag.
VOS_DEB=0.7.0+git261.91a15a1-1
POOL=https://repo.v-os.dev/pool/main/v
WORK=$(mkdir -p "${1:-.vos-sdk}" && cd "${1:-.vos-sdk}" && pwd)
SDK=$WORK/sdk

case "$(uname -m)" in
	x86_64) ARCH=amd64; SUMS="
32aff283f62a7a3c0e28961ac418d8063c34e4a9a75556a033822c6a80288f8d vos
4bb5c823df425d50d414bf772840945b1df95999afe1e2975d92cae46735f9e1 vos-dev
9b54caf90309b8e48d6942e068643c99bad4c758386f4fbbe93434a1751d46ff vos-buildtools" ;;
	aarch64) ARCH=arm64; SUMS="
ea832531627183e3dd6be33207568c9c5ee262b928530c9f0479c0e5bcd0a188 vos
d959f14657df4e8cf77c8544375cc468b22793d3fce465c08b0ac234ce3f404d vos-dev
734f47eaf17242b8d87864ab835e6ef2ccb0db236cd634ff9af4fa4da14dad88 vos-buildtools" ;;
	*) echo "make-sdk: unsupported architecture $(uname -m)" >&2; exit 1 ;;
esac

rm -rf "$SDK" "$WORK/root"; mkdir -p "$WORK/debs" "$WORK/root" "$SDK/lib" "$SDK/bin"
echo "$SUMS" | while read -r sum pkg; do
	[ -n "$pkg" ] || continue
	deb=$WORK/debs/${pkg}_${VOS_DEB}_$ARCH.deb
	[ -f "$deb" ] || curl -fsSL -o "$deb" "$POOL/$pkg/${pkg}_${VOS_DEB}_$ARCH.deb"
	echo "$sum  $deb" | sha256sum -c --quiet
	dpkg-deb -x "$deb" "$WORK/root"
done

R=$WORK/root
cp -a "$R/usr/include" "$SDK/include"
cp -a "$R"/lib/lib*.so* "$R"/usr/lib/lib*.so "$R"/lib/*.a "$SDK/lib/"
cp "$R"/usr/lib/vos/buildtools/rc "$R"/usr/lib/vos/buildtools/xres \
	"$R"/usr/lib/vos/buildtools/resattr "$SDK/bin/"
# shortcut: 0.7.0's arm64 vos-buildtools holds x86-64 binaries, so arm64 builds rc, xres and
# resattr from the tag's source (needs git cmake ninja-build bison flex libfl-dev
# zlib1g-dev); drop this once the arm64 package is native.
if [ "$ARCH" = arm64 ]; then
	[ -d "$WORK/src" ] || git clone -q --depth 1 --branch "$VOS_VERSION" \
		https://github.com/VitruvianOS/Vitruvian.git "$WORK/src"
	mkdir -p "$WORK/src/buildtools"
	( cd "$WORK/src/buildtools" &&
	  cmake -DBUILDTOOLS_MODE=1 -DVOS_DYNAMIC_LINKER=/lib/ld-linux-aarch64.so.1 .. -GNinja &&
	  ninja )
	B=$WORK/src/buildtools/src/bin
	cp "$B/rc/rc" "$B/xres" "$B/resattr" "$SDK/bin/"
fi
sed -e "s|^prefix=.*|prefix=$SDK|" -e "s|^libdir=.*|libdir=$SDK/lib|" \
	-e "s|-I/usr/include|-I$SDK/include|g" -e "s|^Version: *$|Version: $VOS_VERSION|" \
	"$R"/usr/lib/*/pkgconfig/vos.pc > "$SDK/lib/vos.pc"

# libbe needs libnm, libre, libvpx and ICU 76, which a build machine needn't have: leave
# them to the V\OS the app runs on. The app's own undefined symbols still fail the link.
cat > "$SDK/env.sh" <<EOF
# source me: . $SDK/env.sh
export PATH="$SDK/bin:\$PATH"
export PKG_CONFIG_PATH="$SDK/lib"
export LDFLAGS="-L$SDK/lib -Wl,-rpath-link=$SDK/lib -Wl,--unresolved-symbols=ignore-in-shared-libs"
export VOS_VERSION=$VOS_VERSION
EOF
echo "VitruvianOS $VOS_VERSION SDK ($ARCH) in $SDK"
echo "Use it with:   . $SDK/env.sh && TD_ROOT=<tdlib> sh packaging/build-deb.sh"
