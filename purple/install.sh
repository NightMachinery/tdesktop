#!/usr/bin/env bash
# Bundles the Qt frameworks into the built app, signs it and installs it to
# /Applications. See docs/mac/build.md.
set -e

RepoPath="$(cd "$(dirname "$0")/.." && pwd)"
BuildPath="${BuildPath:-$RepoPath/out}"
AppName="${AppName:-Purple Telegram}"
BundleId="com.tdesktop.PurpleTelegram"
Source="$BuildPath/$AppName.app"
# Overridable so a test deploy can go somewhere that is not the installed app.
Target="${Target:-/Applications/$AppName.app}"
LibrariesPath="${LibrariesPath:-$(dirname "$RepoPath")/tdesktop-libs}"

# macdeployqt has to come from the same prefix the app was linked against, or
# the bundled plugins disagree on Qt version with the Qt they are loaded into
# and the app dies with "no Qt platform plugin could be initialized". Same rule
# as build_app.sh, and it has the long version of the comment: the patched
# prefix when purple/build_qt.sh has produced one, otherwise the merged
# Homebrew prefix - whose copy of macdeployqt is additionally pinned by
# pin_deploy_tool() in merge_qt_prefix.py. Setting QtPrefix overrides both.
if [ -z "$QtPrefix" ]; then
    if [ -d "$LibrariesPath/qt-patched" ]; then
        QtPrefix="$LibrariesPath/qt-patched"
    else
        QtPrefix="$LibrariesPath/local/qt"
    fi
fi
MacDeployQt="${MacDeployQt:-$QtPrefix/bin/macdeployqt}"
echo "=== Qt prefix: $QtPrefix ==="

if [ ! -d "$Source" ]; then
    echo "No bundle at $Source - build it first." >&2
    exit 1
fi

# Never clobber a different app that happens to sit at the target path.
if [ -d "$Target" ]; then
    existing="$(/usr/libexec/PlistBuddy -c 'Print CFBundleIdentifier' "$Target/Contents/Info.plist" 2>/dev/null || echo '')"
    if [ "$existing" != "$BundleId" ]; then
        echo "$Target already exists and is '$existing', not '$BundleId'." >&2
        echo "Refusing to overwrite it. Remove it by hand if that is what you want." >&2
        exit 1
    fi
fi

# macdeployqt strips the binary, but only at the very end - after it has run
# install_name_tool once per Qt framework reference, each of which rewrites the
# whole binary. On the 788MB unstripped binary that measured at 625 seconds.
# Stripping it ourselves first leaves 232MB for that loop to chew through, and
# the strip itself takes two seconds.
#
# Resolve line tables while the linked executable's object files are available.
Binary="$Source/Contents/MacOS/$AppName"
Unstripped="$BuildPath/$AppName.unstripped"
SymbolDirectory="$(dirname "$Target")"
if [ "$Target" = "/Applications/$AppName.app" ]; then
    SymbolDirectory="$BuildPath"
fi

macho_uuids() {
    local output
    output="$(/usr/bin/dwarfdump --uuid "$1")" || return
    printf '%s\n' "$output" | awk '
        $1 == "UUID:" {
            gsub(/[()]/, "", $3)
            print $3 "=" $2
        }
    ' | LC_ALL=C sort
}

BinaryUUIDs="$(macho_uuids "$Binary")"
if [ -z "$BinaryUUIDs" ]; then
    echo "No Mach-O UUID in $Binary." >&2
    exit 1
fi
mkdir -p "$SymbolDirectory"
SymbolWork="$(mktemp -d "$SymbolDirectory/.purple-symbols.XXXXXXXX")"
trap 'rm -rf "$SymbolWork"' EXIT
SymbolInput="$Binary"
if [ -f "$Unstripped" ] && [ "$(macho_uuids "$Unstripped")" = "$BinaryUUIDs" ]; then
    SymbolInput="$SymbolWork/$AppName"
    /bin/cp -c "$Unstripped" "$SymbolInput"
fi
DsymName="$AppName.app.dSYM"
Dsym="$SymbolWork/$DsymName"
echo "=== generating $DsymName ==="
nice -n 10 /usr/bin/dsymutil -j 2 "$SymbolInput" -o "$Dsym"

Dwarf="$Dsym/Contents/Resources/DWARF/$AppName"
Slices="$(printf '%s\n' "$BinaryUUIDs" | wc -l)"
if [ "$(macho_uuids "$Dsym")" != "$BinaryUUIDs" ] \
        || ! /usr/bin/otool -arch all -l "$Dwarf" | awk -v slices="$Slices" '
            $1 == "sectname" { lines = ($2 == "__debug_line") }
            lines && $1 == "size" && $2 !~ /^0x0+$/ { ++tables }
            END { exit !(tables == slices) }
        '; then
    echo "Cannot keep matching line tables for $Binary. Relink with debug information first." >&2
    exit 1
fi

if [ "$SymbolInput" = "$Binary" ]; then
    echo "=== keeping unstripped binary in $Unstripped ==="
    cp "$Binary" "$Unstripped"
fi
strip -S -x "$Binary"

# macdeployqt only needs to do its real work once. After the first deploy the
# frameworks and plugins in the bundle are already there and already relinked
# (relink_bundle.py replaces the ones a Qt rebuild changed), and the only
# thing that changed is the main binary. Fixing that up takes one
# install_name_tool pass; macdeployqt takes one per dependency, and there are
# 121 of them, each rewriting the whole binary.
#
# relink_bundle.py hands back to macdeployqt whenever the bundle is not in a
# state it can finish - never deployed, missing plugins or qt.conf, or linking
# something the bundle does not carry. Set ForceDeploy=1 to skip it entirely.
if [ -n "$ForceDeploy" ]; then
    RelinkStatus=2
else
    set +e
    python3 "$RepoPath/purple/relink_bundle.py" "$Source" "$QtPrefix"
    RelinkStatus=$?
    set -e
fi

if [ "$RelinkStatus" -eq 2 ]; then
    echo "=== macdeployqt ==="
    "$MacDeployQt" "$Source"

    # macdeployqt leaves the generic Homebrew rpath in place, and with a
    # relocatable Qt that is fatal: QtCore resolves out of /opt/homebrew/lib,
    # which the full "qt" formula owns, before the copy in the bundle.
    # relink_bundle.py drops the absolute rpaths; there is nothing for it to
    # -change by now, so this is only that.
    echo "=== fixing rpaths after macdeployqt ==="
    python3 "$RepoPath/purple/relink_bundle.py" "$Source" "$QtPrefix"
elif [ "$RelinkStatus" -ne 0 ]; then
    echo "Relinking failed." >&2
    exit "$RelinkStatus"
fi

# The bundle should now carry the patched Qt. If it carries Homebrew's instead,
# the build silently fell back to the merged prefix - a renamed qt-patched, a
# stale CMake cache, a QtPrefix left set - and with it comes back the
# use-after-free of a CGColorSpace that kills the app on a notification
# carrying a userpic with an unusual embedded ICC profile. Byte-identical
# frameworks are the cheapest possible test for that. Not fatal: the Homebrew
# route is still supported, it just has that defect.
BundledQtGui="$Source/Contents/Frameworks/QtGui.framework/Versions/A/QtGui"
BrewQtGui="/opt/homebrew/opt/qtbase/lib/QtGui.framework/Versions/A/QtGui"
if [ -f "$BundledQtGui" ] && [ -f "$BrewQtGui" ] \
        && cmp -s "$BundledQtGui" "$BrewQtGui"; then
    echo "=== warning: this bundle carries Homebrew's unpatched Qt ==="
    echo "    QtGui is byte-identical to /opt/homebrew/opt/qtbase, so none of"
    echo "    upstream's patches are in it - including the fix for the"
    echo "    notification crash. Run purple/build_qt.sh, delete"
    echo "    out/CMakeCache.txt, and rebuild if that was not intended."
fi

#: Signed with a certificate when there is one, because TCC keys its grants -
#: Full Disk Access for the focus detector, in particular - to the app's
#: designated requirement. Ad-hoc has no certificate, so that requirement is
#: the code hash of one exact binary and every build invalidates it. With a
#: certificate the requirement names the identifier and the certificate, and
#: neither moves when the code does. The certificate is self-signed and kept
#: as a file by macos-local-signing, which signs from a throwaway keychain so
#: that codesign never asks for the login password.
#: https://github.com/NightMachinery/macos-local-signing
SigningIdentity="${SigningIdentity:-Purple Telegram Local Signing}"
SignCommand=(codesign --force --deep --sign)
if [ -f "$Source/Contents/Helpers/TelegramWidgetHelper" ] \
        || [ -d "$Source/Contents/XPCServices/TelegramWidgetHelper.xpc" ]; then
    SignCommand=(python3 "$RepoPath/Telegram/build/sign_mac.py" --identity)
fi
if command -v macos-local-signing >/dev/null 2>&1 \
        && macos-local-signing ready "$SigningIdentity"; then
    echo "=== signing as '$SigningIdentity' ==="
    macos-local-signing run "$SigningIdentity" /bin/bash -c '
        bundle=$1
        shift
        exec "$@" "$APPLE_SIGNING_IDENTITY" --keychain "$MACOS_LOCAL_SIGNING_KEYCHAIN" "$bundle"
    ' purple-sign "$Source" "${SignCommand[@]}"
else
    echo "=== signing ad-hoc ==="
    echo "    (to keep TCC grants across builds, install macos-local-signing from"
    echo "     https://github.com/NightMachinery/macos-local-signing and run, once:"
    echo "     macos-local-signing ensure '$SigningIdentity')"
    "${SignCommand[@]}" - "$Source"
fi

echo "=== installing to $Target ==="
rm -rf "$Target"
ditto "$Source" "$Target"

if [ "$(macho_uuids "$Target/Contents/MacOS/$AppName")" != "$BinaryUUIDs" ]; then
    echo "Deployed executable UUID differs from $DsymName." >&2
    exit 1
fi
ditto "$Dsym" "$SymbolDirectory/$DsymName"
printf '%s\n' "$BinaryUUIDs" | paste -sd ' ' - > "$SymbolWork/$DsymName.uuid"
mv -f "$SymbolWork/$DsymName.uuid" "$SymbolDirectory/$DsymName.uuid"
echo "=== kept $SymbolDirectory/$DsymName and its UUID receipt ==="

echo "=== installed ==="
/usr/libexec/PlistBuddy -c 'Print CFBundleIdentifier' "$Target/Contents/Info.plist"
/usr/libexec/PlistBuddy -c 'Print CFBundleName' "$Target/Contents/Info.plist"
du -sh "$Target"
