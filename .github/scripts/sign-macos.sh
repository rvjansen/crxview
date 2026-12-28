#!/bin/bash
# CI imports an ephemeral identity. Local targets use the login Keychain.
set -euo pipefail
[[ $(uname -s) == Darwin ]] || { echo "macOS is required" >&2; exit 1; }
action=${1:-ci}
input=
output=signed
case "$action" in
    ci)
        : "${DEVELOPER_ID_P12:?}" "${DEVELOPER_ID_PASSWORD:?}" "${ASC_KEY_P8:?}" "${ASC_KEY_ID:?}" "${ASC_ISSUER_ID:?}"
        umask 077
        ;;
    sign|notarize|release)
        MAC_ARCH=$(uname -m)
        if [[ $action == notarize ]]; then input=-signed; fi
        if [[ $action != sign ]]; then output=notarized; fi
        ;;
    *) echo "Expected sign, notarize or release" >&2; exit 2 ;;
esac
work=$(mktemp -d "${RUNNER_TEMP:-${TMPDIR:-/tmp}}/crxview.XXXXXXXX")
keychain="$work/signing.keychain-db"
original=()
cleanup() {
    if [[ $action == ci && -f $keychain ]]; then
        security delete-keychain "$keychain" >/dev/null 2>&1 || true
        if (( ${#original[@]} )); then
            security list-keychains -d user -s "${original[@]}" || echo "Could not restore search list" >&2
        fi
    fi
    rm -rf "$work"
}
trap cleanup EXIT

if [[ $action == ci ]]; then
    security list-keychains -d user > "$work/search-list"
    while IFS= read -r path; do
        original+=("$path")
    done < <(sed -E 's/^[[:space:]]*"//; s/"[[:space:]]*$//' "$work/search-list")
    printf '%s' "$DEVELOPER_ID_P12" | base64 -D > "$work/identity.p12"
    printf '%s' "$ASC_KEY_P8" | base64 -D > "$work/AuthKey.p8"
    unset DEVELOPER_ID_P12 ASC_KEY_P8
    password=$(openssl rand -hex 32)
    security create-keychain -p "$password" "$keychain"
    security set-keychain-settings -lut 21600 "$keychain"
    security unlock-keychain -p "$password" "$keychain"
    security list-keychains -d user -s "$keychain" ${original[@]+"${original[@]}"}
    echo "Importing signing identity"
    security import "$work/identity.p12" -k "$keychain" -P "$DEVELOPER_ID_PASSWORD" -T /usr/bin/codesign
    unset DEVELOPER_ID_PASSWORD
    echo "Configuring private key access"
    security set-key-partition-list -S apple-tool:,apple:,codesign: -t private -k "$password" "$keychain" >/dev/null
    echo "Finding Developer ID Application identity"
    identity=$(security find-identity -v -p codesigning "$keychain" | awk '/"Developer ID Application:/{print $2}')
    notary_args=(--key "$work/AuthKey.p8" --key-id "$ASC_KEY_ID" --issuer "$ASC_ISSUER_ID")
else
    notary_args=(--keychain-profile "${NOTARY_PROFILE:-crx-notary}")
    if [[ $action != notarize ]]; then
        identity=${SIGN_IDENTITY:-}
        if [[ $identity == - && $action == sign ]]; then
            output=adhoc
        else
            # Resolve only valid Developer ID Application certificates.
            identity=$(security find-identity -v -p codesigning |
                awk -v id="$identity" '/"Developer ID Application:/ {
                    name=$0; sub(/^[^"]*"/,"",name); sub(/".*$/,"",name)
                    if (id=="" || name==id || toupper(id)==$2) print $2
                }')
        fi
    fi
fi
if [[ $action != notarize && $output != adhoc && ! $identity =~ ^[[:xdigit:]]{40}$ ]]; then
    echo "Expected one valid Developer ID Application identity. Check security find-identity -v -p codesigning and set SIGN_IDENTITY to its fingerprint." >&2
    exit 1
fi

if [[ $action == sign || $action == release ]]; then
    "${MAKE:-make}" all
    python3 .github/scripts/package.py "macos-$MAC_ARCH"
fi

case "${MAC_ARCH:-arm64}" in
    arm64|x86_64) name="crxview-macos-${MAC_ARCH:-arm64}" ;;
    *) echo "Unexpected macOS architecture" >&2; exit 1 ;;
esac
ditto -x -k "build/packages/$name$input.zip" "$work/stage"
stage="$work/stage/$name"
app="$stage/crxview.app"
test -d "$app"
if [[ -n "$(find "$stage" -type l -print -quit)" ]]; then
    echo "Unexpected symlink in release package" >&2
    exit 1
fi

binaries=("$stage/bin/"{rxipfc,inf2ipf,md2ipf,book2md} "$app")
for binary in "${binaries[@]}"; do
    if [[ $output == adhoc ]]; then
        codesign --force --sign - "$binary"
    elif [[ $action != notarize ]]; then
        echo "Signing ${binary##*/}"
        codesign --force --sign "$identity" --timestamp --options runtime "$binary"
    fi
    codesign --verify --strict --verbose=2 "$binary"
    if [[ $output != adhoc ]]; then
        codesign --verify -R='anchor apple generic and certificate leaf[field.1.2.840.113635.100.6.1.13] exists' "$binary"
    fi
done

if [[ $action != sign ]]; then
    ditto -c -k --keepParent "$stage" "$work/submission.zip"
    xcrun notarytool submit "$work/submission.zip" --wait --output-format json \
        "${notary_args[@]}" | tee "$work/result.json"
    if [[ "$(plutil -extract status raw "$work/result.json")" != Accepted ]]; then
        echo "Apple did not accept the notarization submission" >&2
        exit 1
    fi
    xcrun stapler staple "$app"
    xcrun stapler validate "$app"
    spctl --assess --type execute --verbose "$app"
fi
ditto -c -k --keepParent "$stage" "$work/package.zip"
ditto -x -k "$work/package.zip" "$work/verify"
release="$work/verify/$name"
for binary in "$release/bin/"{rxipfc,inf2ipf,md2ipf,book2md} "$release/crxview.app"; do
    codesign --verify --strict --verbose=2 "$binary"
done
if [[ $action != sign ]]; then xcrun stapler validate "$release/crxview.app"; fi
mv "$work/package.zip" "build/packages/$name-$output.zip"
echo "Created build/packages/$name-$output.zip"
