#!/bin/sh
# Proposes mud 0.1.0 to winget: opens a pull request at microsoft/winget-pkgs with the three files
# in manifests/, from a fork in the account that gh is signed in to. docs/notes/release.md says
# what comes before and after. Run it once, from any folder:
#
#   sh .github/release/winget/submit.sh
set -eu

cd "$(dirname "$0")"
version=0.1.0
title="New package: Flicksell.Mudskipper version $version"
branch=Flicksell.Mudskipper-$version
fork=$(gh api user --jq .login)/winget-pkgs

gh repo fork microsoft/winget-pkgs --clone=false
gh api "repos/$fork/git/refs" --silent -f ref="refs/heads/$branch" \
  -f sha="$(gh api repos/microsoft/winget-pkgs/commits/master --jq .sha)"
for file in "manifests/f/Flicksell/Mudskipper/$version"/*.yaml; do
  gh api --method PUT "repos/$fork/contents/$file" --silent \
    -f branch="$branch" -f message="$title" -f content="$(base64 < "$file")"
done
gh pr create --repo microsoft/winget-pkgs --base master --head "${fork%/*}:$branch" --title "$title" \
  --body "mud is a build and package tool for C and C++: https://github.com/flicksell/mudskipper. The manifests pass \`winget validate\`, and \`winget install --manifest\` installs the program on Windows Server 2025."
