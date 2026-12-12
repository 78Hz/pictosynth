#!/usr/bin/env bash
# Turns this source folder into a git repository with pinned submodules,
# makes the first commit and (optionally) pushes it to your GitHub repo.
#
#   ./scripts/init-repo.sh                                    # local repo only
#   ./scripts/init-repo.sh https://github.com/78Hz/pictosynth.git   # ... and push
#
# Works in Git Bash on Windows, and on macOS/Linux.
set -euo pipefail
cd "$(dirname "$0")/.."

if [ -d .git ]; then echo "Already a git repository - nothing to do."; exit 1; fi

git init -b main
rm -rf ext/JUCE ext/clap-juce-extensions

git submodule add https://github.com/juce-framework/JUCE.git ext/JUCE
git -C ext/JUCE checkout -q ae9ad0d7bc5f7a96d11c69b23c1560132aadb99a            # JUCE 9.0.7

git submodule add https://github.com/free-audio/clap-juce-extensions.git ext/clap-juce-extensions
git -C ext/clap-juce-extensions checkout -q 6da5b6dc5b3c342c99409410c2251c3f95a0b761
git add ext/JUCE ext/clap-juce-extensions      # record the pinned commits before updating
git submodule update --init --recursive

git add -A
git commit -q -m "Pictosynth 0.2.0: standalone + VST3/AU/AUv3/AAX/LV2/CLAP, ASIO"
echo "Created the first commit."

if [ -n "${1:-}" ]; then
    git remote add origin "$1"
    git push -u origin main
fi
