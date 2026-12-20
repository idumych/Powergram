# hpkg-tree.sh — the package tree, .PackageInfo and package that build-hpkg.sh
# and build-hpkg-arm64.sh share. Sourced from the project root after
# haiku-app.env, with ARCH, OUT, PKG and REQ (extra requires, one per line,
# each starting with a newline and a tab) set, and set_attrs, which gives the
# app its type and signature. FONTS (optional): font files to ship in
# data/fonts/<cmd>, where app_server finds them; FONTS_LICENSE their licence
# (copied to the documentation) and FONTS_LICENSE_NAME its name as Haiku knows it.

# 2. Package tree, relative to the install location (/boot/system)
rm -rf "$PKG"
mkdir -p "$PKG/apps" "$PKG/bin" "$PKG/data/deskbar/menu/Applications" \
	"$PKG/documentation/packages/$APP_CMD"
cp "$APP_NAME" "$PKG/apps/$APP_NAME"
set_attrs "$PKG/apps/$APP_NAME"
ln -s "../apps/$APP_NAME" "$PKG/bin/$APP_CMD"
ln -s "../../../../apps/$APP_NAME" \
	"$PKG/data/deskbar/menu/Applications/${DESKBAR_NAME:-$APP_NAME}"
cp README.md LICENSE "$PKG/documentation/packages/$APP_CMD/" 2>/dev/null || :
# Fonts the system has no package for here (build-hpkg-arm64.sh: Noto Emoji).
if [ -n "${FONTS:-}" ]; then
	mkdir -p "$PKG/data/fonts/$APP_CMD"
	cp $FONTS "$PKG/data/fonts/$APP_CMD/"
	[ -z "${FONTS_LICENSE:-}" ] || cp "$FONTS_LICENSE" \
		"$PKG/documentation/packages/$APP_CMD/fonts-$(basename "$FONTS_LICENSE")"
fi
# Other files the app needs (haiku-app.env: "built-file:path-in-package").
for pair in ${HPKG_EXTRA_FILES:-}; do
	from=${pair%%:*}; to=${pair#*:}
	mkdir -p "$PKG/$(dirname "$to")"
	cp "$from" "$PKG/$to"
	# Tracker lists only add-ons typed as executables.
	addattr -t mime BEOS:TYPE application/x-vnd.Be-elfexecutable "$PKG/$to"
	# An add-on with a signature of its own (the Deskbar item's, by which
	# the Desktop finds it for the replicant): taken from its .rdef.
	rdef=src/deskbar/$(basename "$to").rdef
	if [ -f "$rdef" ]; then
		sig=$(sed -n 's/.*app_signature "\(.*\)".*/\1/p' "$rdef")
		[ -n "$sig" ] && addattr -t mime BEOS:APP_SIG "$sig" "$PKG/$to"
	fi
done

# 3. .PackageInfo
DESC=$(sed -e 's/\\/\\\\/g' -e 's/"/\\"/g' -e '2,$s/^/\t/' "$DESCRIPTION_FILE")
# Packages this one takes over (an earlier name of the app).
REPLACES=""
if [ -n "${HPKG_REPLACES:-}" ]; then
	REPLACES="replaces		{"
	for r in $HPKG_REPLACES; do REPLACES="$REPLACES
	$r"; done
	REPLACES="$REPLACES
}"
fi
LICENSES_MORE=""
[ -z "${FONTS_LICENSE_NAME:-}" ] || LICENSES_MORE="
	\"$FONTS_LICENSE_NAME\""
cat > "$PKG/.PackageInfo" <<EOF
name			$APP_CMD
version			$VERSION-$REVISION
architecture	$ARCH
summary			"$SUMMARY"
description		"$DESC"
packager		"$PACKAGER"
vendor			"$APP_NAME"
copyrights		{
	"$COPYRIGHT"
}
licenses		{
	"$LICENSE_NAME"$LICENSES_MORE
}
urls			{
	"$HOMEPAGE"
}
provides		{
	$APP_CMD = $VERSION
	app:$APP_NAME = $VERSION
	cmd:$APP_CMD
}
requires		{
	haiku >= r1~beta6$REQ
}
$REPLACES
EOF

# 4. Package. The licence must be one Haiku knows or one shipped in the
#    package; `package create` says which when it isn't.
rm -f "$OUT"
package create -C "$PKG" "$OUT"
package list -i "$OUT" >/dev/null
