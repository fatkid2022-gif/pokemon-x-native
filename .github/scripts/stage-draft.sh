#!/usr/bin/env bash
# Only add a new ZIP to a draft deliberately opened for this exact commit.
# Leave published releases and existing assets alone.
set -euo pipefail
[[ "$GITHUB_REF_NAME" =~ ^release/([0-9]+\.[0-9]+\.[0-9]+)$ ]] || exit 0
version="${BASH_REMATCH[1]}"
tag="$1-v$version"
archive="$2"
[[ $# == 2 && -f "$archive" && "$archive" == *"-$version.zip" ]]
target="$(gh release view "$tag" --json isDraft,targetCommitish --jq 'select(.isDraft) | .targetCommitish' 2>/dev/null || true)"
if [[ "$target" == "$GITHUB_SHA" ]]; then
    gh release upload "$tag" "$archive"
    echo "staged=true" >> "$GITHUB_OUTPUT"
fi
