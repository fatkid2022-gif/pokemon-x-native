#!/usr/bin/env bash
set -euo pipefail

if [[ "$(uname -s)" != Darwin || "$(uname -m)" != arm64 ]]; then
    echo "Ce script doit tourner dans un terminal ARM64 sur Mac Apple Silicon." >&2
    exit 1
fi

brew install node ghidra
export GHIDRA_INSTALL_DIR="${GHIDRA_INSTALL_DIR:-$(brew --prefix ghidra)/libexec}"
export JAVA_HOME="${JAVA_HOME:-$(brew --prefix openjdk@25)/libexec/openjdk.jdk/Contents/Home}"
npx rea-agents@latest doctor --provider ghidra --json
npx rea-agents@latest setup --client codex
npx rea-agents@latest doctor --client codex --json
