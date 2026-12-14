#!/bin/bash
# tools/fetch-sdk.sh <folder>
#
# Kode's plugin SDK from rask-project/kode's releases: the newest
# KodeSdk-<major>.<minor>-… with the manifest's major and at least its minor,
# unpacked into <folder>; prints its lib/cmake/KodeSdk (for -DKodeSdk_DIR).
set -euo pipefail

folder=$1
sdk=$(jq -r .sdk kode-plugin.json)
major=${sdk%%.*}
minor=${sdk#*.}

pick=$(gh release list --repo rask-project/kode --limit 50 --json tagName --jq '.[].tagName' | while read -r tag; do
    gh release view "$tag" --repo rask-project/kode --json assets \
        --jq ".assets[].name | select(test(\"^KodeSdk-${major}\\\\.[0-9]+\\\\.[0-9]+-macos-arm64\\\\.tar\\\\.xz$\"))" |
        while read -r name; do
            version=${name#KodeSdk-}
            version=${version%%-macos*}
            found=$(echo "$version" | cut -d. -f2)
            if [ "$found" -ge "$minor" ]; then echo "$tag $name"; fi
        done
done | head -n 1)
if [ -z "$pick" ]; then
    echo "No Kode release ships SDK ${major}.x at least ${sdk}." >&2
    exit 1
fi
read -r tag name <<<"$pick"
mkdir -p "$folder"
gh release download "$tag" --repo rask-project/kode --pattern "$name" --dir "$folder" --clobber
tar -C "$folder" -xJf "$folder/$name"
echo "$folder/${name%.tar.xz}/lib/cmake/KodeSdk"
