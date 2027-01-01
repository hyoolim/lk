#!/bin/sh
# Builds and installs Madi, and builds its extension for VS Code. Runs once, when the container is made
set -eu
cd "$(dirname "$0")/.."

sudo apt-get update -qq
sudo apt-get install -y -qq cmake ninja-build

cmake --preset release
cmake --build --preset release --target madi madi-web madi-connection
sudo cmake --install build/release > /dev/null

cd editors/vscode
npm ci --silent
npm run --silent package
