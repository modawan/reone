#!/usr/bin/env bash
# Create a draft pre-release or refresh a draft or the moving nightly release.
#
# usage: upload-release.sh TAG FILE...
# Needs GH_TOKEN and GITHUB_SHA (set by GitHub Actions).
set -euo pipefail

tag=$1
shift
notes="Commit: $GITHUB_SHA"

# List releases with the publisher's token so drafts are included. Fail closed
# on API errors or ambiguous matches left by earlier concurrent publishers.
state=$(gh api --paginate 'repos/{owner}/{repo}/releases?per_page=100' |
    jq -ser --arg tag "$tag" '
        [.[][] | select(.tag_name == $tag)] |
        if length == 0 then "missing"
        elif length == 1 then (.[0].draft | tostring)
        else error("Multiple releases for " + $tag) end')

case "$state" in
    missing)
        gh release create --verify-tag --draft --prerelease \
            --title "Reone $tag" --notes "$notes" -- "$tag" "$@"
        ;;
    true|false)
        if [[ $state == false && $tag != nightly ]]; then
            echo "Refusing to replace published release $tag" >&2
            exit 1
        fi
        gh release upload --clobber -- "$tag" "$@"
        gh release edit --notes "$notes" -- "$tag"
        ;;
    *)
        echo "Unexpected release state for $tag: $state" >&2
        exit 1
        ;;
esac
