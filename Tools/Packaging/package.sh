#!/usr/bin/env bash
# Bloom Verb. Copyright (C) 2026 Blush Audio.
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Package a release build of Bloom Verb for one platform.
#
#   Tools/Packaging/package.sh <macos|windows|linux> <version> <artefacts dir> <output dir>
#
# <artefacts dir> is the build's BloomVerb_artefacts/<config> folder (holding VST3/ and, on
# macOS, AU/). Writes to <output dir>:
#   macos    BloomVerb-<version>-macOS.pkg      installs the AU and VST3 for all users
#   windows  BloomVerb-<version>-Windows.zip    the VST3 plus install notes
#   linux    BloomVerb-<version>-Linux.tar.gz   the VST3 plus install notes
# Every package carries LICENSE and THIRD-PARTY-NOTICES.md, as the GPL and the notices require.
#
# macOS signing, each step on only when its variable is set (release.yml sets all three):
#   MACOS_SIGN_APP=<identity>        codesign the AU and VST3 (hardened runtime, secure timestamp)
#   MACOS_SIGN_INSTALLER=<identity>  sign the .pkg
#   MACOS_NOTARY_PROFILE=<profile>   notarise the .pkg and staple the ticket (needs both above)
# An identity can be any part of the certificate's name that matches one identity, e.g.
# "Developer ID Application". The profile is a notarytool keychain profile, made once with
#   xcrun notarytool store-credentials <profile> --apple-id <id> --team-id <team>
# Without them the package is unsigned, which is fine for local testing.
set -euo pipefail

[ $# -eq 4 ] || { sed -n '5,24p' "$0" | sed 's/^# \{0,1\}//'; exit 2; }
platform=$1 version=$2 artefacts=$3 out=$4
root=$(cd "$(dirname "$0")/../.." && pwd)
name="BloomVerb-$version"
vst3="$artefacts/VST3/Bloom Verb.vst3"

[ -d "$vst3" ] || { echo "error: no VST3 at $vst3" >&2; exit 1; }
mkdir -p "$out"
out=$(cd "$out" && pwd)
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

install_notes() {   # $1 = where the VST3 goes
    cat <<NOTES
Bloom Verb $version (VST3) by Blush Audio

Install: copy the "Bloom Verb.vst3" folder into
    $1
then rescan plug-ins in your DAW.

Bloom Verb is free software under the GNU General Public License, version 3 or later: see
LICENSE. Third-party licences are in THIRD-PARTY-NOTICES.md. Source code for this release:
https://github.com/Blush-Audio/BloomVerb/tree/v$version
NOTES
}

case $platform in
macos)
    au="$artefacts/AU/Bloom Verb.component"
    [ -d "$au" ] || { echo "error: no AU at $au" >&2; exit 1; }
    for bundle in "$au" "$vst3"; do
        bin=$(find "$bundle/Contents/MacOS" -type f | head -1)
        archs=$(lipo -archs "$bin")
        for arch in arm64 x86_64; do
            case " $archs " in *" $arch "*) ;;
                *) echo "error: $bundle is not universal ($archs)" >&2; exit 1 ;; esac
        done
    done

    sign_app=${MACOS_SIGN_APP:-} sign_installer=${MACOS_SIGN_INSTALLER:-}
    notary=${MACOS_NOTARY_PROFILE:-}
    if [ -n "$notary" ] && { [ -z "$sign_app" ] || [ -z "$sign_installer" ]; }; then
        echo "error: notarising needs MACOS_SIGN_APP and MACOS_SIGN_INSTALLER too" >&2; exit 1
    fi

    # One component package per format. Bundles must not be relocatable, or the installer may
    # "update" a stray copy elsewhere on disk (a build folder, say) instead of installing.
    component_pkg() {   # $1 bundle, $2 id suffix, $3 install location
        local stage="$work/stage-$2"
        mkdir -p "$stage"
        ditto "$1" "$stage/$(basename "$1")"
        if [ -n "$sign_app" ]; then
            codesign --force --sign "$sign_app" --options runtime --timestamp "$stage/$(basename "$1")"
            codesign --verify --strict --verbose=1 "$stage/$(basename "$1")"
        fi
        pkgbuild --analyze --root "$stage" "$work/$2.plist" > /dev/null
        plutil -replace 0.BundleIsRelocatable -bool NO "$work/$2.plist"
        pkgbuild --quiet --root "$stage" --component-plist "$work/$2.plist" \
            --identifier "com.blushaudio.bloomverb.$2" --version "$version" \
            --install-location "$3" "$work/pkgs/BloomVerb-$2.pkg"
    }
    mkdir -p "$work/pkgs" "$work/resources"
    component_pkg "$au"   au   /Library/Audio/Plug-Ins/Components
    component_pkg "$vst3" vst3 /Library/Audio/Plug-Ins/VST3

    # The installer shows the GPL as the licence page; the notices go in as a readme page.
    cp "$root/LICENSE" "$work/resources/LICENSE.txt"
    cp "$root/THIRD-PARTY-NOTICES.md" "$work/resources/THIRD-PARTY-NOTICES.txt"
    sed "s/@VERSION@/$version/g" "$root/Tools/Packaging/macos/distribution.xml" > "$work/distribution.xml"
    pkg="$out/$name-macOS.pkg"
    sign_args=()
    [ -n "$sign_installer" ] && sign_args=(--sign "$sign_installer" --timestamp)
    productbuild --quiet --distribution "$work/distribution.xml" --resources "$work/resources" \
        --package-path "$work/pkgs" ${sign_args[@]+"${sign_args[@]}"} "$pkg"
    [ -n "$sign_installer" ] && pkgutil --check-signature "$pkg"

    if [ -n "$notary" ]; then
        # Notarising the .pkg covers the bundles inside it. On a rejection, print Apple's log.
        result=$(xcrun notarytool submit "$pkg" --keychain-profile "$notary" --wait \
            --timeout 1h --output-format json) || true
        echo "$result"
        status=$(plutil -extract status raw - <<< "$result" 2>/dev/null || echo unknown)
        if [ "$status" != Accepted ]; then
            id=$(plutil -extract id raw - <<< "$result" 2>/dev/null || true)
            [ -n "$id" ] && xcrun notarytool log "$id" --keychain-profile "$notary" || true
            echo "error: notarisation $status" >&2; exit 1
        fi
        xcrun stapler staple "$pkg"
        spctl --assess --type install --verbose=2 "$pkg"
    fi
    echo "wrote $pkg"
    ;;
windows|linux)
    dir="$work/$name"
    mkdir -p "$dir"
    cp -R "$vst3" "$dir/"
    cp "$root/LICENSE" "$root/THIRD-PARTY-NOTICES.md" "$dir/"
    if [ "$platform" = windows ]; then
        install_notes 'C:\Program Files\Common Files\VST3' | sed 's/$/\r/' > "$dir/INSTALL.txt"
        file="$name-Windows.zip"
        if command -v 7z > /dev/null; then (cd "$work" && 7z a -tzip -bd "$out/$file" "$name" > /dev/null)
        else (cd "$work" && zip -qr "$out/$file" "$name"); fi
    else
        install_notes '~/.vst3 (just for you) or /usr/lib/vst3 (all users)' > "$dir/INSTALL.txt"
        file="$name-Linux.tar.gz"
        tar -C "$work" -czf "$out/$file" "$name"
    fi
    echo "wrote $out/$file"
    ;;
*)
    echo "error: unknown platform $platform" >&2; exit 2 ;;
esac
