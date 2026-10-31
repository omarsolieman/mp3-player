#!/usr/bin/env bash
# Starts pyghidra-mcp (stdio) on the MP3 player's Ghidra project.
export JAVA_HOME="$HOME/.local/opt/jdk25"
export GHIDRA_INSTALL_DIR="$HOME/.local/opt/ghidra"
export PATH="$JAVA_HOME/bin:$HOME/.local/bin:$PATH"
here="$(cd "$(dirname "$0")/.." && pwd)"
exec pyghidra-mcp --transport stdio --project-path "$here/ghidra/yp3.gpr" "$@"
