#!/usr/bin/env bash
# Firefin's release, as CI makes it (.github/workflows/ci.yml): every push to main that passed all its checks becomes
# the numbered release the apps update themselves from.
#
#   tools/release.sh <folder with the three files>
#
# Told through the environment:
#   VERSION       0.1.<CI run number>: the release is tagged v$VERSION and called "Firefin $VERSION"
#   PUBLISH       1 to publish; anything else is a dry run, which puts everything together (the files under their
#                 release names, checksums.txt, the notes), checks it and prints it, and writes nothing to GitHub
#   SIGNED_WITH   "release" when the Android job signed the APK with the release key (it checks that against the key)
#   CERTIFICATE   the SHA-256 of the certificate the Android job found in the APK
#   GITHUB_SHA    the commit being released; GH_REPO and GH_TOKEN for the gh tool
#
# What it publishes:
#   v$VERSION        a release marked latest, with Firefin-$VERSION.apk, Firefin-x86_64.AppImage, Firefin-mac.zip and
#                    checksums.txt (the SHA-256 of each, which the apps check a download against); its notes are the
#                    subjects of the commits since the release before. Older releases are kept.
#   android-preview  the pre-release the first Firefin builds (up to 0.1.112) look at for their updates, replaced
#                    with the same three files, so those installs reach a build that updates from the releases.
set -euo pipefail

dist="${1:?the folder with the APK, the AppImage and the Mac zip}"
version="${VERSION:?VERSION must be set (0.1.<run number>)}"
publish="${PUBLISH:-0}"
sha="${GITHUB_SHA:-$(git rev-parse HEAD)}"
tag="v$version"

failed=0
# A problem stops a real release; a dry run (a branch, a fork without the key) only says so.
problem() {
    if [ "$publish" = 1 ]; then echo "::error::$*"; failed=1; else echo "::warning::$* (a release from main would stop here)"; fi
}

case "$version" in
    *[!0-9.]* | "" | .* | *. | *..*) echo "::error::VERSION must be numbers and dots, not \"$version\""; exit 1 ;;
esac

# ---- the files, under the names the apps look for
apk="Firefin-$version.apk"
files=("$apk" "Firefin-x86_64.AppImage" "Firefin-mac.zip")
out="$(mktemp -d)"
trap 'rm -rf "$out"' EXIT
for f in "${files[@]}"; do
    found="$(find "$dist" -name "$f" -type f -print -quit)"
    if [ -z "$found" ] || [ ! -s "$found" ]; then echo "::error::$f isn't among the built files in $dist"; exit 1; fi
    cp "$found" "$out/$f"
done

# ---- the APK must carry the release key's signature: a phone can't install anything else over a release
if [ "${SIGNED_WITH:-}" != "release" ]; then
    problem "the APK isn't signed with the release key (the Android job says: ${SIGNED_WITH:-nothing})"
fi
sdk="${ANDROID_SDK_ROOT:-${ANDROID_HOME:-}}"
apksigner="$(ls -d "$sdk"/build-tools/*/apksigner 2>/dev/null | sort -V | tail -n 1 || true)"
if [ -n "$apksigner" ]; then
    # The file about to be published is the one the Android job checked: the same certificate.
    cert="$("$apksigner" verify --print-certs "$out/$apk" 2>/dev/null | sed -n 's/^.*Signer.* certificate SHA-256 digest: //p' | head -n 1 || true)"
    if [ -z "$cert" ]; then
        problem "the APK has no signature apksigner can read"
    elif [ "$cert" != "${CERTIFICATE:-}" ]; then
        problem "the APK's certificate ($cert) isn't the one the Android job checked (${CERTIFICATE:-none})"
    else
        echo "The APK is signed with the ${SIGNED_WITH:-unknown} key: certificate SHA-256 $cert"
    fi
else
    problem "there's no apksigner here to check the APK's signature with"
fi

# ---- checksums.txt: the SHA-256 of each file, as sha256sum writes and reads them
(cd "$out" && sha256sum "${files[@]}" > checksums.txt && sha256sum --check --quiet checksums.txt)
for f in "${files[@]}"; do
    grep -qE "^[0-9a-f]{64}  $f\$" "$out/checksums.txt" || { echo "::error::checksums.txt has no line for $f"; exit 1; }
done

# ---- the notes: the subjects of the commits since the release before (main's own line of them), as plain text
# The newest release that isn't this one (when the job runs again, this one is already there).
previous="$(gh api "repos/${GH_REPO:?GH_REPO must be set}/releases?per_page=30" \
    --jq "[.[] | select((.draft or .prerelease) | not) | .tag_name | select(. != \"$tag\")][0] // \"\"" 2>/dev/null || true)"
# Before the first numbered release: since the last preview build.
if [ -z "$previous" ] || ! git rev-parse -q --verify "refs/tags/$previous" > /dev/null; then previous=""; fi
if [ -z "$previous" ] && git rev-parse -q --verify refs/tags/android-preview > /dev/null; then previous="android-preview"; fi
if [ -n "$previous" ] && git merge-base --is-ancestor "$previous" "$sha" 2>/dev/null; then
    range="$previous..$sha"
    since=" since $previous"
else
    range="$sha"
    since=""
fi
git log --first-parent --max-count=40 --format='- %s' "$range" > "$out/notes.txt"
if [ ! -s "$out/notes.txt" ]; then echo "The same Firefin as $previous, built again." > "$out/notes.txt"; fi

# ---- what there is
echo
echo "Release $tag, \"Firefin $version\", of $sha$since"
echo
(cd "$out" && ls -l "${files[@]}" checksums.txt)
echo
echo "checksums.txt:"
cat "$out/checksums.txt"
echo
echo "Notes:"
cat "$out/notes.txt"
echo
if [ -n "${GITHUB_STEP_SUMMARY:-}" ]; then
    {
        if [ "$publish" = 1 ]; then echo "### Firefin $version"; else echo "### Firefin $version (a dry run: nothing was published)"; fi
        echo '```'
        cat "$out/checksums.txt"
        echo
        cat "$out/notes.txt"
        echo '```'
    } >> "$GITHUB_STEP_SUMMARY"
fi

if [ "$publish" != 1 ]; then
    echo "A dry run: nothing was published."
    exit 0
fi
if [ "$failed" != 0 ]; then
    echo "::error::not released"
    exit 1
fi

# ---- the numbered release, marked latest: what the apps ask GitHub for. This run's own release is replaced when the
# job runs again; every other release stays.
assets=()
for f in "${files[@]}" checksums.txt; do assets+=("$out/$f"); done
if gh release view "$tag" > /dev/null 2>&1; then gh release delete "$tag" --yes --cleanup-tag; fi
gh release create "$tag" "${assets[@]}" --target "$sha" --title "Firefin $version" --notes-file "$out/notes.txt" --latest
echo "Published $tag"

# ---- the preview pre-release the first builds look at, replaced with the same files (never the latest release)
preview=()
for f in "${files[@]}"; do preview+=("$out/$f"); done
gh release delete android-preview --yes --cleanup-tag || true
gh release create android-preview "${preview[@]}" --prerelease --latest=false --target "$sha" \
    --title "Firefin preview ${version##*.}" \
    --notes "Firefin $version, for the first Firefin builds, which look here for their updates. Everyone else: the newest release is at https://github.com/${GH_REPO}/releases/latest and Firefin updates itself from there."
echo "Replaced the android-preview pre-release"
