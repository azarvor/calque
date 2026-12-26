#!/usr/bin/env bash
# Release only the files produced by this manual run.
set -euo pipefail

mode=$1
tag=$2
if [[ $GITHUB_EVENT_NAME != workflow_dispatch || ! $tag =~ ^v[0-9]+\.[0-9]+\.[0-9]+$ ]]; then
    echo 'Expected a manual run and a tag like v1.2.3.' >&2
    exit 1
fi

# Check before building and again with write access to include saved drafts.
repo="repos/$GITHUB_REPOSITORY"
refs=$(gh api "$repo/git/matching-refs/tags/$tag" --jq '.[].ref')
releases=$(gh api --paginate "$repo/releases?per_page=100" --jq '.[].tag_name')
if grep -Fxq "refs/tags/$tag" <<< "$refs" || grep -Fxq "$tag" <<< "$releases"; then
    echo "::error::A tag, draft or release already exists for $tag."
    exit 1
fi
if [[ $mode == check ]]; then
    exit 0
fi
[[ $mode == publish ]] || exit 1

files=(
    calque-windows-x64.zip
    calque-linux-x64.tar.gz
    calque-freebsd-x64.tar.gz
    calque-macos-x64.tar.gz
    calque-macos-arm64.tar.gz
    calque.html
)
assets=()
for file in "${files[@]}"; do
    path="$RUNNER_TEMP/calque-dist/$file"
    if [[ ! -f $path || ! -s $path ]]; then
        echo "::error::Missing or empty release file $file."
        exit 1
    fi
    assets+=("$path")
done

url="$GITHUB_SERVER_URL/$GITHUB_REPOSITORY/releases/download/$tag"
notes=$(<.github/release-notes.md)
args=(--repo "$GITHUB_REPOSITORY" --target "$GITHUB_SHA" --title "Calque $tag"
      --generate-notes --notes "${notes//DOWNLOAD_URL/$url}")
case "$DRAFT" in
    true) args+=(--draft) ;;
    false) ;;
    *) echo 'Invalid draft setting.' >&2; exit 1 ;;
esac

# gh uploads all assets to a draft before making the release public.
link=$(gh release create "$tag" "${assets[@]}" "${args[@]}")
echo "$link"
printf '### [Calque %s](%s)\n' "$tag" "$link" >> "$GITHUB_STEP_SUMMARY"
