#!/bin/bash
# Puts the files in wasm/ that CI has just built into a pull request, or updates the one that is still open.
# Needs GH_TOKEN and a repository that allows GitHub Actions to create pull requests.
set -euo pipefail
branch=ci/update-wasm

if git diff --quiet -- wasm; then
    echo 'The files are up to date, so something else went wrong in the job before.'
    exit 0
fi

commit=$(git rev-parse HEAD)
git switch -C "$branch"
git add -u -- wasm
git -c user.name='github-actions[bot]' -c user.email='41898282+github-actions[bot]@users.noreply.github.com' \
    commit -m "Rebuild the wasm files from ${commit::7}"
gh auth setup-git
# Nobody else works on this branch. It always is one commit on top of main.
git push --force origin "$branch"

if [[ $(gh pr list --head "$branch" --base main --state open --json number --jq length) == 0 ]]; then
    gh pr create --head "$branch" --base main --title 'Update the wasm files' --body "\
The files in \`wasm/\` on \`main\` did not match their sources. This has the ones that CI built.

Select **Approve workflows to run** below to run CI here. GitHub does not start it on its own for pull requests from Actions.
More commits to \`main\` update this pull request, and replace whatever else is on its branch."
fi
