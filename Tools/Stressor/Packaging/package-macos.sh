#!/bin/bash
# Packages a built Stressor.app as a .pkg that installs into /Applications.
# The identifier and version are the app's own.

set -euo pipefail

usage() {
    cat << 'EOF'
Usage: package-macos.sh --app PATH --output PATH (--sign IDENTITY [--keychain PATH] | --unsigned)

  --app PATH        the app bundle, already signed and stapled for a release
  --output PATH     the .pkg to write
  --sign IDENTITY   Developer ID Installer identity to sign the .pkg with
  --keychain PATH   the keychain holding that identity
  --unsigned        leave the .pkg unsigned, for testing
EOF
}

die() {
    echo "package-macos.sh: $1" >&2
    exit 1
}

app=""
output=""
identity=""
keychain=""
unsigned=false

while [ $# -gt 0 ]; do
    case "$1" in
        --app | --output | --sign | --keychain)
            [ $# -ge 2 ] && [ -n "$2" ] || die "$1 needs a value"
            case "$1" in
                --app) app="${2%/}" ;;
                --output) output="$2" ;;
                --sign) identity="$2" ;;
                --keychain) keychain="$2" ;;
            esac
            shift 2
            ;;
        --unsigned)
            unsigned=true
            shift
            ;;
        --help)
            usage
            exit 0
            ;;
        *)
            usage >&2
            die "unknown argument: $1"
            ;;
    esac
done

[ -n "$app" ] || die "--app is required"
[ -n "$output" ] || die "--output is required"
[ -f "$app/Contents/Info.plist" ] || die "not an app bundle: $app"

if [ "$unsigned" = true ]; then
    [ -z "$identity$keychain" ] || die "--unsigned excludes --sign and --keychain"
else
    [ -n "$identity" ] || die "pass --sign IDENTITY, or --unsigned"
fi

read_info() {
    /usr/libexec/PlistBuddy -c "Print :$1" "$app/Contents/Info.plist"
}

identifier="$(read_info CFBundleIdentifier)"
version="$(read_info CFBundleShortVersionString)"
[ -n "$identifier" ] && [ -n "$version" ] || die "the app has no identifier or version"

work="$(mktemp -d "${TMPDIR:-/tmp}/stressor-pkg.XXXXXX")"
trap 'rm -rf "$work"' EXIT

bundle="${app##*/}"
mkdir "$work/root"
ditto "$app" "$work/root/$bundle"

# Not relocatable, so the app always lands in /Applications rather than
# wherever a copy of it was last seen.
cat > "$work/component.plist" << EOF
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<array>
	<dict>
		<key>BundleHasStrictIdentifier</key>
		<true/>
		<key>BundleIsRelocatable</key>
		<false/>
		<key>BundleIsVersionChecked</key>
		<true/>
		<key>BundleOverwriteAction</key>
		<string>upgrade</string>
		<key>RootRelativeBundlePath</key>
		<string>$bundle</string>
	</dict>
</array>
</plist>
EOF

pkgbuild --root "$work/root" \
    --component-plist "$work/component.plist" \
    --install-location /Applications \
    --identifier "$identifier" \
    --version "$version" \
    "$work/component.pkg"

arguments=(--package "$work/component.pkg")
if [ "$unsigned" = false ]; then
    arguments+=(--sign "$identity" --timestamp)
    if [ -n "$keychain" ]; then
        arguments+=(--keychain "$keychain")
    fi
fi

mkdir -p "$(dirname "$output")"
rm -f "$output"
productbuild "${arguments[@]}" "$output"

if [ "$unsigned" = false ]; then
    pkgutil --check-signature "$output"
fi
